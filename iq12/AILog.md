# kaos-customgpu-iq12 — Engineering & Calibration Log

## Device Target
- **Device**: iQOO 12 (`I2220` / `PD2307BF_EX_A_16.2.18.1.W30`)
- **OS / Vendor Split**: Android 16 (SDK 36, OriginOS 6) over Vendor API 34 (`ro.vndk.version = 34`)
- **SoC / GPU**: Qualcomm Snapdragon 8 Gen 3 (`SM8650`, `pineapple`), `Adreno750v2` (`chip_id = 0x43051401`)
- **Kernel**: `6.1.145-android14-11` (`msm_kgsl.ko`, `adreno_gpu_core_gen7_9_1`)

---

## 2026-12-14: Phase 1 — Live Hardware, KGSL & Gralloc Calibration

### Findings (Verified via `../tools/kgsl_ahb_probe.c` & Disassembly)
1. **KGSL Hardware & Feature Probing (`/dev/kgsl-3d0`)**:
   - `chip_id = 0x43051401`, `gmem_sizebytes = 0x300000` (3072 KiB), `highest_bank_bit = 16`, `min_access_length = 32`, `ubwc_mode = 4`, `speed_bin = 3`, `device_bitness = 48`.
   - `KGSL_PROP_IS_LPAC_ENABLED = 1`, `KGSL_PROP_IS_RAYTRACING_ENABLED = 1`, `KGSL_PROP_IS_FASTBLEND_ENABLED = 1`, `KGSL_PROP_IS_AQE_ENABLED = 1`.
   - `KGSL_PROP_UCHE_GMEM_VADDR = 0x1000000`, `KGSL_PROP_GPU_VA64_SIZE = 0x4000000000`.
   - `IOCTL_KGSL_TIMELINE_CREATE` succeeds (`rc=0`).
   - `IOCTL_KGSL_GPUOBJ_ALLOC` with `KGSL_MEMFLAGS_IOCOHERENT | KGSL_MEMFLAGS_USE_CPU_MAP` returns `flags = 0x100c0000` (kernel clears `KGSL_MEMFLAGS_IOCOHERENT`, consistent with `/sys/devices/virtual/kgsl/kgsl/coherent = 0`).
2. **Gralloc / Mapper Stack**:
   - Device ships HIDL `mapper@4.0` (`android.hardware.graphics.mapper@4.0-impl-qti-display.so`) ONLY — no AIDL AIMapper 5 exists.
   - `qtigralloc::private_handle_t` binary layout verified live and via `mapper4_qti.so` disassembly:
     - `version = 12`, `numFds = 2` (`fd` @ `+0x0c`, `fd_metadata` @ `+0x10`), `numInts = 26`.
     - `magic = 0x676d736d` (`'gmsm'`) @ `+0x14`, `flags` @ `+0x18`, `width` @ `+0x1c`, `height` @ `+0x20`, `unaligned_width` @ `+0x24`, `unaligned_height` @ `+0x28`, `format` @ `+0x2c`, `layer_count` @ `+0x34`, `id` @ `+0x38/+0x3c`, `usage` @ `+0x40/+0x44`, `size` @ `+0x48`, `offset` @ `+0x4c`.
   - Verified `0x10000000` (`GRALLOC_USAGE_PRIVATE_ALLOC_UBWC`) on `AHardwareBuffer_allocate` sets `flags = 0x0a100088` (`PRIV_FLAGS_UBWC_ALIGNED | PRIV_FLAGS_TILE_RENDERED`) and allocates 8,417,280 bytes for 1080x1920 RGBA8888.

---

## 2026-12-14: Phase 2 & 3 — Mesa Patch Stack, Hardware Fault Fixes & Live Verification

### Issues Found & Fixed
1. **Android 16 Deferred Swapchain Binding & Fallback Gralloc Blindness**:
   - Built atop Mesa 27.0.0-devel (`16542c5a33ebdc5ec67b525631918e8b551afe98`), which carries `tu_android_get_wsi_memory()` (fixes `AcquireNextImageKHR -> tu_BindImageMemory2` `SIGSEGV` at `0x70`) and MR 44838 (`kgsl_syncobj_merge`).
   - Added [`patches/qtigralloc/u_gralloc_qtigralloc.c`](patches/qtigralloc/u_gralloc_qtigralloc.c) via `add_qtigralloc4_backend.py`: directly decodes QTI `private_handle_t` + `fd_metadata` (`ColorMetaData` @ `+0x28`), fixing upstream `YUV420_NV12` AHB import failures (`vr=-1000072003` -> `VK_SUCCESS`).
2. **Missing QTI UBWC Swapchain Usage Flag (`0x10000000`) on `A7XX`**:
   - Initial A/B testing revealed `StevenMXZ`'s `add_ubwc_swapchain_usage.py` only set `device->vk.ahb_vendor_usage_compressed = 0x10000000ull` for `device->info->chip == A8XX`, leaving `Adreno 750` at `0x300`.
   - Extended `ahb_vendor_usage_compressed = 0x10000000ull` to `A7XX` in `apply_iqoo12_patches.py`; verified `VkAndroidHardwareBufferUsageANDROID` now reports `0x10000300` (matching Stock Qualcomm `0762.36`).
3. **`CP: AHB bus error` on `0x8e07` (`RB_CCU_CNTL`) & `0x8e01` (`RB_RBP_CNTL`)**:
   - Kernel `dmesg` during Turnip benchmarks showed ~686/sec `kgsl kgsl-3d0: CP: AHB bus error, CP_RL_ERROR_DETAILS_0:0x10008e07` on ALL upstream Turnip drivers (`Turnip-Rutabaga-v3`, `Turnip_v26.0.0_R3_CB_Perf_Fix`), caused by `tu6_init_static_regs` writing `0x8e0x` `RB` (`pipe_br`) registers while `CP_SET_THREAD_BOTH` (or `bv=true` bin preamble) was active.
   - Guarded `RB_CCU_CNTL` (`0x8e07`) and `0x8e00..0x8eff` `magic_raw` writes (`RB_RBP_CNTL` `0x8e01`, `RB_DBG_ECO_CNTL` `0x8e04`, `RB_CCU_DBG_ECO_CNTL` `0x8e06`) with `!bv` and `CP_SET_THREAD_BR`/`CP_SET_THREAD_BOTH` brackets on `A7XX`.
   - Verified **`AHB_ERR_COUNT=0`** in `dmesg`.
4. **Gen 7 Context Recovery & Opt-In `TU_KGSL_PWR_HINT=1`**:
   - Extended `kgsl_recovery_enabled()` to `gen == 7`. Kept `KGSL_CONSTRAINT_PWR_MAX` opt-in (`TU_KGSL_PWR_HINT=1`).

### Controlled 5-Driver A/B Verification (`../tools/vk_bench_verify.c`, `--iters 300 --comp-loops 512`)
| Driver | API | UBWC Usage | `RGBA8_UBWC_MUTABLE` | `RGBA8_LINEAR` | `YUV420_NV12` | Gfx (1200 passes) | Comp (FMA) | `dmesg` AHB Errors |
|---|---|---|---|---|---|---|---|---|
| Stock Qualcomm `0762.36` (`--loader`) | `1.3.128` | `0x10000300` | PASS | PASS | PASS | `437.57 ms` (`2742.4/s`) | `321.60 ms` (`200.32 GFLOPS`) | `0` |
| `Turnip-Rutabaga-v3` (`--icd`) | `1.4.359` | `0x300` | PASS | PASS | **FAIL** (`-1000072003`) | `446.17 ms` (`2689.5/s`) | `330.96 ms` (`194.66 GFLOPS`) | `10` (`+18` supp.) |
| `Turnip_v26.0.0_R3_CB_Perf_Fix` (`--icd`) | `1.4.330` | `0x300` | PASS | PASS | **FAIL** (`-1000072003`) | `479.89 ms` (`2500.6/s`) | `251.20 ms` (`256.46 GFLOPS`) | `10` (`+673` supp.) |
| **`kaos-customgpu-iq12` DEFAULT** (`--icd`) | **`1.4.370`** | **`0x10000300`** | **PASS** | **PASS** | **PASS** (`QTI Gralloc4`) | **`429.50 ms` (`2793.9/s`)** | `328.48 ms` (`196.13 GFLOPS`) | **`0`** |
| `kaos-customgpu-iq12` `TU_KGSL_PWR_HINT=1` | `1.4.370` | `0x10000300` | PASS | PASS | PASS | `465.85 ms` (`2576.0/s`) | `325.23 ms` (`198.09 GFLOPS`) | `0` |

### Root Mode Live App Verification (`KaosGFX`) & Clean Restore
- **ANGLE OFF (`dev.kaos.kaosgfx.spike.vkprobe`, unpatched)**: Loaded carrier `vulkan.adreno.so` + full 31-lib native Adreno GLES/QTI Gralloc/QSPM closure from `com.google.android.apps.wellbeing`, logged `Using QTI Gralloc4 direct backend (kaos-customgpu-iq12)` and `kaos-customgpu-iq12 (Mesa 27.0.0-devel (git-16542c5a33))`, `0` AHB bus errors, `0` new tombstones (`64 -> 64`).
- **ANGLE ON (`com.playdigious.sor4.epic`, unpatched)**: Loaded `libGLESv2_angle.so` over carrier `kaos-customgpu-iq12`, logged `Renderer (Vulkan 1.4.370 (Turnip Adreno (TM) 750 (0x43051401)))` + `Using QTI Gralloc4 direct backend (kaos-customgpu-iq12)`, `0` AHB bus errors, `0` new tombstones (`64 -> 64`).
- Cleanly restored `ro.gfx.driver.0`, `updatable_driver_production_opt_in_apps`, `angle_gl_driver_selection_*`, and carrier `/lib`.

---

## 2026-12-14: Phase 4 — `TU_KGSL_PWR_HINT` Kernel Fix (`KGSL_CONTEXT_PWR_CONSTRAINT`)

### Root Cause
- Disassembly of `msm_kgsl.ko::adreno_drawobj_set_constraint` (`0x7af10–0x7af2c`) showed KGSL skips `kgsl_pwrctrl_set_constraint()` unless **`KGSL_CONTEXT_PWR_CONSTRAINT` (`0x00000800`)** is set in `kgsl_drawctxt_create.flags`.

### Fix & Verification (`../tools/vk_bench_verify.c` with live `clock_mhz` readout)
- Updated `patches/apply_iqoo12_patches.py` so `kgsl_context_create()` sets `KGSL_CONTEXT_PWR_CONSTRAINT` when `TU_KGSL_PWR_HINT=1` prior to `IOCTL_KGSL_DRAWCTXT_CREATE`, then applies `KGSL_CONSTRAINT_PWR_MAX` via `IOCTL_KGSL_SETPROPERTY`.
- Re-ran controlled 4-way A/B verification (`--iters 300 --comp-loops 512`):
  - **Stock Qualcomm `0762.36` (`--loader`)**: Gfx `472.12 ms` (`2541.7/s` @ `231 MHz`), Comp `325.12 ms` (`198.16 GFLOPS` @ `231 MHz`), `AHB_ERR_COUNT=0`.
  - **`Turnip_v26.0.0_R3_CB_Perf_Fix` (`--icd`)**: Gfx `488.24 ms` (`2457.8/s` @ `231 MHz`), Comp `332.10 ms` (`193.99 GFLOPS` @ `231 MHz`), `YUV420_NV12` **FAIL** (`-1000072003`), `AHB_ERR_COUNT=10`.
  - **`kaos-customgpu-iq12` Default (`--icd`)**: Gfx `486.22 ms` (`2468.0/s` @ `231 MHz`), Comp `322.99 ms` (`199.46 GFLOPS` @ `231 MHz`), `YUV420_NV12` **PASS**, `AHB_ERR_COUNT=0`.
  - **`kaos-customgpu-iq12` `TU_KGSL_PWR_HINT=1` (`--icd`)**: Gfx **`162.91 ms` (`7366.1/s` @ `903 MHz`)**, Comp **`99.38 ms` (`648.29 GFLOPS` @ `903 MHz`)**, `YUV420_NV12` **PASS**, `AHB_ERR_COUNT=0`, `logcat`: `kaos-customgpu-iq12: TU_KGSL_PWR_HINT enabled for ctx 18`.

---

## 2026-12-14: Phase 5 — Shared `kaos_tuning` Perf Stack, KGSL IB Chunking & Benchmark Forensics

### Findings & Fixes
1. **Shared `patches/kaos/apply_kaos_perf.py` Migration**:
   - Deduplicated `TU_KGSL_PWR_HINT` from `iq12/patches/apply_iqoo12_patches.py` into shared `../patches/kaos/apply_kaos_perf.py --target iq12`, adding `src/util/kaos_tuning.{c,h}` (SELinux-safe `<carrier>/lib/arm64/kaosgfx_tuning.conf` via `dladdr()` + Shizuku sdcard fallback + env vars + built-in profiles), auto Android on-disk shader cache (`/data/user/<user_id>/<pkg>/cache/mesa_shader_cache/`), and runtime `drirc` overrides.
2. **Geekbench 7 `Fluid Simulation = 0` Root Cause (`KGSL_MAX_NUMIBS = 2000`)**:
   - Live Geekbench internal logging (`libgeekbench.so + 0x8361ab0` log level `2 → 0`) captured `vkQueueSubmit(queue_, 1, &submit_info, VK_NULL_HANDLE) returned -4` (`VK_ERROR_DEVICE_LOST`) 27 ms after `Fluid Simulation` optimization completed.
   - Disassembly of `msm_kgsl.ko::kgsl_ioctl_gpu_command` (`0x89250`) confirmed the kernel rejects `req.numcmds > 2000` (`0x7d0`) with `-EINVAL`.
   - Added automatic `max_kgsl_cmds = 1024` chunking in `tu_knl_kgsl.cc::kgsl_queue_submit()` (wait sync on first chunk, profiling + final timestamp on last chunk).
3. **A/B Tuning Telemetry & Verification**:
   - **Geekbench 7 (`com.primatelabs.parkdale`)**: Proved `cached_coherent=1` + `restrict_sg64=1` regressed compute (`1970 → 1847`) by routing `DEVICE_LOCAL` allocations through CPU-snooped IO-coherent memory and halving wave size `128 → 64`. With `pwr_hint=1, disk_cache=1` + KGSL IB chunking (Doc 6, warm 680 MHz): overall Vulkan score jumped **`1970 → 4251` (+115.8%)**, **Fluid Simulation** went **`0 → 8328`** (`valid=1`, `0.815 s/iter`, SSIM ≥ 0.94 pass), **Video Filter** `11522 → 12744`, and warm-cache optimize times dropped up to 60× (`Background Blur 5.19 s → 0.10 s`, `Face Tracking 1.48 s → 0.02 s`).
   - **3DMark Steel Nomad Light (`com.futuremark.dmandroid.application`)**: Verified `5.6 MB` auto `mesa_shader_cache` (zero SELinux denials), cutting warm init from **`21.64 s → 17.38 s` (-20%)**; observed iQOO thermal daemon capping GPU clock `770 → 680 MHz` above `36 °C` battery temp, setting built-in 3DMark profile to `force_cb=1, icache_miss=1, disk_cache=1, pwr_hint=0`.
   - Rebuilt `dist/kaos-customgpu-iq12.zip` (`2.5M`), staged into `/sdcard/Download/KaosGFX/kaos-customgpu-iq12.zip` and active wellbeing carrier on `10BDC11TCR0004P`, and cleaned temporary `/data/local/tmp/*` scratch binaries.

