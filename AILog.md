# AILog: `kaos-customgpu` Monorepo

## Consolidation Summary (2026-12-14)

Consolidated the three standalone per-device Mesa Turnip repositories (`kaos-customgpu-iq12`, `kaos-customgpu-f7`, `kaos-customgpu-x60`) into a single unified Git monorepo at `kaos-customgpu` on `main` (forked from [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) @ `1d4a3f2`).

### Structure & Shared Infrastructure
- **Shared Mesa & Tooling Cache (git-ignored)**: Single Mesa `16542c5a33ebdc5ec67b525631918e8b551afe98` checkout under `turnip_workdir/mesa` and single Python `.venv` (`mako`, `pyyaml`, `packaging`), cutting local disk duplication by ~950 MB while producing all three ZIP packages into `dist/`.
- **Unified Hardware Probes (`tools/`)**: [`tools/msm_kgsl.h`](tools/msm_kgsl.h), [`tools/kgsl_ahb_probe.c`](tools/kgsl_ahb_probe.c), and [`tools/vk_bench_verify.c`](tools/vk_bench_verify.c) (with cross-SoC thermal zone fallbacks `gpuss-0`, `gpuss-0-usr`, `gpu-0`, `skin-msm-therm`, `skin-therm-usr`).
- **Device Subdirectories**:
  - [`iq12/`](iq12) — iQOO 12 (`SM8650`, Adreno 750 v2, Android 16 / Vendor API 34) → `dist/kaos-customgpu-iq12.zip` ([`iq12/AILog.md`](iq12/AILog.md))
  - [`f7/`](f7) — Poco F7 (`SM8735`, Adreno 825, Android 16 AOSP no-VNDK / `QtiMapper5`) → `dist/kaos-customgpu-f7.zip` ([`f7/AILog.md`](f7/AILog.md))
  - [`x60/`](x60) — Vivo X60 5G (`SM8250`, Adreno 650 v3, Android 14 / Vendor API 30 / `Ka0SRooT`) → `dist/kaos-customgpu-x60.zip` ([`x60/AILog.md`](x60/AILog.md))
- **Unified Build Orchestration**: [`build_all.sh`](build_all.sh) builds all targets (or filtered subset `./build_all.sh <target>...`) into `dist/`.

### Verification After Consolidation
- Executed `./build_all.sh` building `iq12`, `f7`, and `x60` sequentially against shared `turnip_workdir/mesa` and `.venv`:
  - `dist/kaos-customgpu-iq12.zip`, `dist/kaos-customgpu-f7.zip`, and `dist/kaos-customgpu-x60.zip` all built cleanly (`exit 0`), passed `unzip -tq`, and passed ELF `DT_NEEDED` verification.

---

## Geekbench 7 & 3DMark Performance Forensics (iQOO 12 `10BDC11TCR0004P`, 2026-12-14)

Empirical comparison of Stock Qualcomm (`0762.36`) vs `kaos-customgpu-iq12` loaded in Root Mode (`com.google.android.apps.wellbeing` carrier) without extra env vars:

### 1. Geekbench 7.1.0 GPU (Vulkan) — `/data/data/com.primatelabs.parkdale/files/history.db`
- **Overall Score**: Run 1 Stock `Adreno (TM) 750` = **4916** vs Run 2 `Turnip Adreno (TM) 750` = **1858** / Run 3 = **1970**
- **Per-Workload Breakdown (Run 3 Turnip vs Run 1 Stock)**:
  - **Faster on Turnip**: `Path Tracer` **9610 vs 5763** (`1.67×`), `Super Resolution` **16502 vs 11636** (`1.42×`), `Face Tracking` **10474 vs 9479** (`1.10×`), `Background Blur` **9552 vs 8804** (`1.08×`)
  - **Slower on Turnip**: `Horizon Detection` **13503 vs 16483** (`0.82×`), `Photo Filter` **11935 vs 14566** (`0.82×`), `Video Filter` **11522 vs 13825** (`0.83×`), `RAW` **10347 vs 13322** (`0.78×`)
  - **Major Collapse / Zero**: `Particle Physics` **5679 vs 17336** (`0.33×`, runtime `0.982 s` vs `0.322 s`), `Fluid Simulation` **0 vs 9443** (`units=0, runtimes=[], valid=0`), `Feature Matching` **0 vs 0** (invalid on both drivers)
- **Takeaway**: `Fluid Simulation` contributing `0` heavily suppresses the geometric mean alongside `Particle Physics` (`0.33×`), even though compute-heavy/texture workloads like `Path Tracer` (+67%) and `Super Resolution` (+42%) actually beat Stock on iQOO 12.

### 2. 3DMark Steel Nomad Light — `com.futuremark.dmandroid.application`
- Latest Turnip run (`2026-12-14T15-55-50-739.zip`): Overall Score **1321**, `SteelNomadLightGraphicsTest1 = 9.79 FPS`, adapter `Turnip Adreno (TM) 750`, resolution `1260x2800`, workload init `21.6 s` (`0..21637 ms`), active run `60.0 s` (`24893..84923 ms`).

### 3. Root Causes Identified in Source & Telemetry
1. **`TU_KGSL_PWR_HINT` is opt-in (`false` by default) and uninjected in Root Mode**: `kgsl_context_create()` only sets `KGSL_CONTEXT_PWR_CONSTRAINT` + `KGSL_CONSTRAINT_PWR_MAX` when `TU_KGSL_PWR_HINT=1`. Root Mode sets `ro.gfx.driver.0` without injecting env vars into third-party APKs (`com.futuremark.dmandroid.application`, `com.primatelabs.parkdale`), so Turnip relies solely on KGSL DCVS without Qualcomm QSPM boosts (`vendor.qti.qspmhal.IQspmhal` / `qspmHal`) or `libadreno_app_profiles.so` game tuning (`RenderModeHwVizBinning`).
2. **`tu_allow_concurrent_binning=false` by default (`src/freedreno/vulkan/tu_drirc_gen.py`)**: Concurrent binning (BV/BR parallel binning+rendering) is disabled by default on `A7XX+` because upstream Turnip tuned it conservatively for desktop translations, whereas Stock Qualcomm `vulkan.adreno.so` enables Concurrent Binning + HwVizBinning + `libadreno_app_profiles.so` heuristics on 3DMark.
3. **Android Disk Shader Cache disabled by default (`src/util/disk_cache_os.c`)**: Under `DETECT_OS_ANDROID`, `disk_cache_enabled()` defaults `disable_by_default = true` unless `mesa.shader.cache.disable=false` + writable `mesa.shader.cache.dir` are set, whereas Stock caches compiled pipelines and shaders on disk.
4. **`IOCOHERENT` stripped on KGSL & `WRITECOMBINE` host-coherent fallback (`tu_knl_kgsl.cc` / `tu_device.cc`)**: Because KGSL clears `KGSL_MEMFLAGS_IOCOHERENT` (`has_cached_coherent_memory = false`) and `!DETECT_ARCH_ARM` disables non-coherent cached types on AArch64 (`has_cached_non_coherent_memory = false`), Turnip exposes only one uncached `WRITECOMBINE` memory type (`VK_MEMORY_PROPERTY_DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT`), hurting CPU/GPU ping-pong readbacks vs Stock's cached/GSL paths.
5. **Compiler & Extension Differences (`ir3` vs `libllvm-qgl` / `VK_KHR_cooperative_matrix`)**: Mesa `ir3` differs in register pressure, shared-memory scheduling, and LPAC/wave tuning compared to Qualcomm's proprietary `libllvm-qgl`/`libllvm-glnext` compiler (visible in `Particle Physics` `0.33×` and `Horizon/Photo/Video/RAW` `~0.80×`).

---

## Deep Forensics, Shared Perf Layer & KGSL IB Chunking Fix (2026-12-14)

### 1. Closed-Source Qualcomm Plug-In Audit
- Inspected `/vendor/lib64/libadreno_app_profiles.so` and `/data/vendor/gaming/` (QSPM `vendor.qti.qspmhal-V1-ndk.so`): **zero** profiles exist for 3DMark (`com.futuremark.dmandroid.application`) or Geekbench 7 (`com.primatelabs.parkdale`), so direct `KGSL_CONTEXT_PWR_CONSTRAINT` + `KGSL_CONSTRAINT_PWR_MAX` strictly outperforms QSPM injection.
- `libllvm-qgl.so` exposes a private `QGLC_*` ABI tightly coupled to `vulkan.adreno.so` and cannot be swapped into Mesa `ir3`.
- Native Adreno GLES companion closure (31 libs) is already wired into `KaosGFX` Root Mode.

### 2. Root Cause of Geekbench 7 `Fluid Simulation = 0` (`VK_ERROR_DEVICE_LOST`)
- Enabled Geekbench 7's internal Android logger live on iQOO 12 (`libgeekbench.so + 0x8361ab0` log level `2 → 0`) and captured the exact failure 27 ms after `Fluid Simulation` optimization completed:
  `[ERROR:gpu_workload.cpp(195)] vkQueueSubmit(queue_, 1, &submit_info, VK_NULL_HANDLE) returned -4` (`VK_ERROR_DEVICE_LOST`).
- Disassembled `kgsl_ioctl_gpu_command` in both iQOO 12 (`SM8650`) and Poco F7 (`SM8735`) `msm_kgsl.ko`:
  `ldr w8, [x2, #0x14]; cmp w8, #0x7d0; b.hi return_einval` — the KGSL kernel hard-caps `req.numcmds` at **`2000` (`0x7d0`, `KGSL_MAX_NUMIBS`)** and returns `-EINVAL` (`-22`) immediately with zero GPU fault!
- `Fluid Simulation` (`FS.update`) submits `>2000` IB1 command buffers in a single `vkQueueSubmit`. Upstream Mesa `tu_knl_kgsl.cc` passed the full `submit->commands` array in one `IOCTL_KGSL_GPU_COMMAND`, triggering `-EINVAL` → `vk_device_set_lost()`.
- **Fix (`patches/kaos/apply_kaos_perf.py`)**: Chunk `IOCTL_KGSL_GPU_COMMAND` batches > `1024` IBs into sequential in-order submits on the same `queue->msm_queue_id` (wait sync on first chunk, profiling + final timestamp on last chunk). Submits `<= 1024` IBs remain on the zero-overhead single-ioctl path.

### 3. Shared `patches/kaos/apply_kaos_perf.py` Stack (Wired into `iq12`, `f7`, `x60`)
- Added `src/util/kaos_tuning.{c,h}` in `src/util/meson.build` with SELinux-safe config lookup (`env` → `<carrier>/lib/arm64/kaosgfx_tuning.conf` via `dladdr()` → `/sdcard/Android/data/<pkg>/files/kaosgfx/` → built-in profiles).
- Auto-enabled Android on-disk shader cache in `src/util/disk_cache_os.c` (`/data/user/<user_id>/<pkg>/cache/mesa_shader_cache/`, gated to app UIDs `>= 10000`).
- Wired `kaos_tuning_get()->pwr_hint` into `kgsl_context_create()` and `drirc` overrides (`allow_concurrent_binning`, `independent_icache_miss`, `override_uncached_as_cache_coherent`, `restrict_subgroup_size_64`, `expose_device_local_only_memory_type`, `autotune_algo`) into `tu_init_dri_options()`.
- Deduplicated the per-device `TU_KGSL_PWR_HINT` hunks from `iq12/patches/apply_iqoo12_patches.py`, `f7/patches/apply_f7_patches.py`, and `x60/patches/apply_x60_patches.py`.

### 4. Empirical A/B Benchmark Verification on iQOO 12 (`10BDC11TCR0004P`)
- **Geekbench 7 A/B Tuning Discovery**:
  - Enabling `cached_coherent=1` (`override_uncached_as_cache_coherent`) + `restrict_sg64=1` (`restrict_subgroup_size_64`) **regressed** compute scores (`1970 → 1847`: Path Tracer `9610 → 8290`, Photo Filter `11935 → 9950`, Particle Physics `5679 → 4976`) because `override_uncached_as_cache_coherent` forces all `DEVICE_LOCAL` allocations through CPU-cache-snooped IO-coherent memory and `restrict_subgroup_size_64` forces `IR3_SINGLE_ONLY` (halving Adreno 750 wave size from 128 → 64). Built-in profile updated to `pwr_hint=1, disk_cache=1` only.
  - Live `particle` optimizer trace confirmed every workgroup size `32..512` runs in `~0.040 s` (`1.13 ms/iter` vs Stock `0.36 ms/iter`), confirming the remaining `Particle Physics` gap is `ir3` vs `libllvm-qgl` shader codegen.
- **Geekbench 7 After KGSL IB Chunking Fix (Doc 6, warm at 680 MHz)**:
  - **Overall Vulkan Score**: **`1970` → `4251` (+115.8% / 2.16×)** (Stock cool 770 MHz: `4916`; Doc 6 warm 680 MHz scales to ~4750 at 770 MHz).
  - **`Fluid Simulation`**: **`0 (valid=0)` → `8328 (valid=1, 0.815 s/iter, SSIM >= 0.94 PASSED)`** (Stock: `9443` at 770 MHz).
  - **`Video Filter`**: **`11522` → `12744` (+10.6%)**.
  - **Warm-Cache Optimize Speedup**: `Background Blur` `5.19 s → 0.10 s`, `Face Tracking` `1.48 s → 0.02 s`, `Super Resolution` `2.55 s → 0.18 s`.
- **3DMark Steel Nomad Light (Auto On-Disk Shader Cache + Thermal Analysis)**:
  - Confirmed `/data/user/0/com.futuremark.dmandroid.application/cache/mesa_shader_cache/` auto-created (`5.6 MB`) with zero SELinux denials.
  - Warm shader cache cut `INITIALIZATION_COMPLETED` from **`21.64 s` → `17.38 s` (-20%)** (`-35%` vs cold cache write `26.80 s`).
  - Observed iQOO thermal daemon caps GPU clock `770 MHz → 680 MHz` (`-11.7%`) once battery temp exceeds `36 °C` (`1321` @ `33.9 °C` vs `1198` @ `35.6–36.3 °C` with `cb=1, icache=1` vs `1196` @ `36.8–37.4 °C` with `cb=0, icache=0`); therefore 3DMark built-in profile sets `pwr_hint=0` (avoiding init-phase pre-heating), `force_cb=1`, `icache_miss=1`, `disk_cache=1`.
- **All 3 Targets Rebuilt & Verified**: `./iq12/build.sh` and `./build_all.sh f7 x60` produced `dist/kaos-customgpu-{iq12,f7,x60}.zip` cleanly with verified `DT_NEEDED`, `kaosgfx_tuning.conf`, `TU_KGSL_PWR_HINT`, and KGSL IB chunking symbols.

---

## High-ROI Compiler, Cache, SELinux & `ir3` Forensics Pass (2026-12-14)

### 1. Compiler & Build Optimizations (`iq12/build.sh`, `f7/build.sh`, `x60/build.sh`)
- Enabled `-O3`, `-Db_ndebug=true` (strips hot-loop `assert()`), Clang ThinLTO (`-Db_lto=true -Db_lto_mode=thin -Dallow-broken-lto=true`), and hardware-verified per-SoC ISA tuning inside Meson cross-file `[built-in options]`:
  - `iq12` & `f7`: `-march=armv8.6-a+fp16+dotprod+rcpc+i8mm+bf16 -mtune=cortex-x4` (Note: `/proc/cpuinfo` on SM8650 confirmed Qualcomm disables SVE/SVE2 in silicon — `-march=armv9-a` triggered `SIGILL` due to SVE emission, whereas `armv8.6-a+...` matches 100% of live CPU features across Cortex-A520/A720/X4).
  - `x60`: `-march=armv8.2-a+fp16+dotprod+rcpc -mtune=cortex-a77`.
- **Measured CPU-Side Speedup (`vk_bench_verify --iters 300 --comp-loops 512` at identical `903 MHz` on iQOO 12)**:
  - **Gfx (1200 passes)**: `162.91 ms` (`7366.1 pass/s`) → **`116.34 ms` (`10314.4 pass/s`, +40.0%)** (`avg_submit_ms 0.543 → 0.388 ms`).
  - **Compute (FMA)**: `99.38 ms` (`648.29 GFLOPS`) → **`82.66 ms` (`779.39 GFLOPS`, +20.2%)**.
  - **`particle_bench2` (`wg=1024`)**: `0.164 ms/iter` → **`0.113 ms/iter` (+45%)**.

### 2. Runtime Tuning, Compact DB Cache, Lazy `pwr_hint` & Zero SELinux Property Spam (`patches/kaos/apply_kaos_perf.py`)
- **`os_misc.c`**: Skipped `"vendor."` Android sysprop prefix for untrusted apps (`getuid() >= 10000`); verified live on 3DMark: **`0`** `Access denied finding property "vendor.mesa.*"` warnings.
- **`disk_cache.c` & `mesa_cache_db_multipart.c`**: Switched Android default shader cache to compact LRU-evicted `DISK_CACHE_DATABASE` with 8 parts (`mesa_shader_cache_db/part0..part7` + `index`), verified created cleanly under `/data/user/0/com.futuremark.dmandroid.application/cache/mesa_shader_cache_db/`.
- **`tu_queue.h` & `tu_knl_kgsl.cc`**: Deferred `IOCTL_KGSL_SETPROPERTY(KGSL_PROP_PWR_CONSTRAINT, KGSL_CONSTRAINT_PWR_MAX)` from `kgsl_context_create()` to first non-empty GPU submit (`queue->kgsl_pwr_applied_ctx != queue->msm_queue_id`) so enumeration/shader-compile-only contexts never pre-heat the SoC.
- **`kaos_tuning.{h,c}` & `tu_device.cc`**: Added `no_cons_lrz` (`disable_conservative_lrz`), `no_cons_fdm` (`disable_conservative_fdm_binning`), and JSON `"autotuneAlgo"` parsing.

### 3. `particle.spv` `ir3` Disassembly Findings (`IR3_SHADER_DEBUG=disasm`)
- Captured full `ir3` assembly for Geekbench 7 `particle.spv` (`187 instr, 69 nops, 118 non-nops, 6 full regs, 0 half, 0 spills, 16 max_waves, double_threadsize=1`).
- Confirmed zero register spilling and full 16-wave occupancy; the remaining gap vs Qualcomm `libllvm-qgl` on `Particle Physics` stems from `ir3` not unrolling/software-pipelining dynamic-trip-count `while (j < num_particles)` loops (leaving 19 NOP cycles + immediate `(sy)` stall after every single `isam.v` inside the 20-instruction inner loop).

### 4. All 3 Targets Rebuilt & Verified
- Rebuilt `dist/kaos-customgpu-iq12.zip` (`3.0M`), `dist/kaos-customgpu-f7.zip` (`3.0M`), and `dist/kaos-customgpu-x60.zip` (`2.9M`) cleanly with verified `DT_NEEDED` and zero errors.



