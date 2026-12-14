# kaos-customgpu-f7

Device-specific Mesa Turnip Vulkan driver fork (`a8xx-patched`, Vulkan `1.4.370`) calibrated and verified for the **Poco F7** (**Adreno 825** / `SM8735` / `onyx` / Android 16 AOSP).

Built on top of [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (`1d4a3f2`) and Mesa `main` (`16542c5a33`), targeting real-world AOSP `QtiMapper5` (`AIMapper 5`), QTI UBWC swapchain compatibility, YUV420 (`NV21`/`NV12`) AHB support, KGSL context stability, and optional `TU_KGSL_PWR_HINT=1` max-power clock scaling.

---

## Hardware & System Profile (Poco F7 `25053PC47I`)

| Component | Observed Value |
|---|---|
| Device / SoC | Poco F7 (`onyx`) • `SM8735` (`sun`) |
| GPU / Chip ID | Qualcomm **Adreno 825** (`0x44030000`, `speed_bin=242`) |
| GMEM / UBWC | `2432 KiB` (`0x260000`), `highest_bank_bit=16`, `min_access_length=32`, `ubwc_mode=5` (`KGSL_UBWC_5_0`) |
| GPU Capabilities | `LPAC`, `RAYTRACING`, `FASTBLEND`, `AQE`, `TIMELINE_CREATE` (`IOCOHERENT` stripped: `0x100c0000`) |
| Kernel & Clocks | `6.6.138-Darkness` • 11 GPU OPPs `264–1150 MHz` (`thermal_pwrlevel=3` caps sustained load at `937 MHz`) |
| OS & Gralloc | Android 16 AOSP (`SDK 36`) over Vendor API `202404`, `ro.vndk.version=""` (no VNDK APEX), `QtiMapper5` (`AIMapper 5` SP-HAL) |

---

## Key Device-Specific Changes

All Poco F7 calibration patches live in [`patches/apply_f7_patches.py`](patches/apply_f7_patches.py) and are applied after the upstream `a8xx-patched` stack by [`build.sh`](build.sh):

- **`AIMapper 5` (`QtiMapper5`) Direct SP-HAL Probe**: Probes `sphal("mapper.qti.so")` and `sphal("hw/mapper.qti.so")` directly before `opendir("/vendor/lib64/hw")`, eliminating SELinux directory-read failures inside sandboxed AOSP app processes.
- **`QtiMapper5` YUV420 Layout & Metadata FD Fix (`u_gralloc_aimapper.c`)**:
  - Derives `DRM_FORMAT_NV12`, `DRM_FORMAT_NV21`, `DRM_FORMAT_YUV420`, `DRM_FORMAT_YVU420`, and `DRM_FORMAT_P010` from AIDL `SMT_PLANE_LAYOUTS` component metadata (`Y=1`, `CB=2`, `CR=4`, bit offsets, `sampleIncrement`) when `QtiMapper5` returns `fourcc == 0` on `AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420` (`0x23`).
  - Prevents 1-plane RGB UBWC plane collapse on multi-plane YUV buffers (`!is_yuv`).
  - Fixes non-disjoint `fd_index` assignment so Qualcomm's auxiliary `data[1]` `fd_metadata` file descriptor is never bound as chroma plane 1.
- **Vulkan Android `NV21` / `YUV420` External Format Mapping (`src/vulkan/runtime/vk_android.c`)**: Maps `DRM_FORMAT_YUV420` to `VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM` and `DRM_FORMAT_NV21` (Poco F7's native `hal_format=0x23` layout) to `VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` with R↔B `samplerYcbcrConversionComponents` swizzle.
- **QTI UBWC Swapchain Usage (`0x10000300`)**: Advertises `0x10000000` alongside `add_ubwc_swapchain_usage.py` + `tu-vauzi-mutable-ubwc.patch`, matching stock `vulkan.adreno.so`.
- **Full `a8xx-patched` Feature & Errata Stack**: Includes `VK_EXT_mesh_shader` compute emulation, half-wave subgroup support, A8XX cube-map sanitization, bindless descriptor invalidation, virtual CS fetch, Gen8 IR3 profiles, LRZ color mask, `RB_RESOLVE_CR_CNTL`, and KGSL context recovery.
- **Shared Performance, Shader Cache & KGSL IB Chunking Stack ([`../patches/kaos/apply_kaos_perf.py`](../patches/kaos/apply_kaos_perf.py))**:
  - **KGSL Large-Submit IB Chunking**: Chunks `IOCTL_KGSL_GPU_COMMAND` submits `> 1024` IBs into sequential in-order submissions, staying under `msm_kgsl.ko`'s verified `KGSL_MAX_NUMIBS = 2000` (`0x7d0` @ `0x81850`) `-EINVAL` limit.
  - **Auto Android On-Disk Shader Cache**: Persists Turnip shader pipelines in `/data/user/<user_id>/<pkg>/cache/mesa_shader_cache/` for app UIDs `>= 10000`.
  - **SELinux-Safe Per-App Runtime Tuning (`kaos_tuning.c`)**: Reads `env` → `<carrier>/lib/arm64/kaosgfx_tuning.conf` (via `dladdr()`) → `/sdcard/Android/data/<pkg>/files/kaosgfx/` → built-in profiles, supporting runtime `pwr_hint` (`KGSL_CONTEXT_PWR_CONSTRAINT` + `KGSL_CONSTRAINT_PWR_MAX`), concurrent binning, icache miss, disk cache, cached-coherent, subgroup 64, and device-local-only toggles.
- **NDK r29 Compatibility**: Fixes `buffer_handle_t` casts and removes `-Werror=gnu-empty-initializer` for clean Clang 19+ builds.

---

## Verified On-Device Benchmarks (Poco F7 `73ccb990`)

Measured with [`../tools/vk_bench_verify.c`](../tools/vk_bench_verify.c) (`--iters 300 --comp-loops 512`):

| Driver Arm | Vulkan API | Gralloc / UBWC `0x10000300` | AHB (`UBWC` / `LINEAR` / `YUV420`) | Gfx (`pass/s` / Clock) | Compute (`GFLOPS` / Clock) | KGSL Faults |
|---|---|---|---|---|---|---|
| Stock Qualcomm (`Adreno 825`) | `1.3.284` | Stock / **YES** | **PASS / PASS / PASS** | `3087.5/s` (`264 MHz`) | `217.09 GFLOPS` (`264 MHz`) | `0` |
| `Turnip_Gen8_V38` | `1.4.363` | Fallback / NO (`0x300`) | PASS / PASS / **FAIL** (`-1000072003`) | `3897.0/s` (`264 MHz`) | `329.80 GFLOPS` (`362 MHz`) | `0` |
| `a8xx-turnip-gen8-sync-V29` | `1.4.353` | Fallback / NO (`0x300`) | PASS / PASS / **FAIL** (`-1000072003`) | `3069.9/s` (`264 MHz`) | `299.27 GFLOPS` (`362 MHz`) | `0` |
| **`kaos-customgpu-f7` (Default)** | **`1.4.370`** | **`AIMapper 5 SP-HAL` / YES** | **PASS / PASS / PASS** | `2851.1/s` (`264 MHz`) | `387.37 GFLOPS` (`510 MHz`) | **`0`** |
| **`kaos-customgpu-f7` (`TU_KGSL_PWR_HINT=1`)** | **`1.4.370`** | **`AIMapper 5 SP-HAL` / YES** | **PASS / PASS / PASS** | **`7420.4/s` (`937 MHz`, 2.40× Stock)** | **`822.94 GFLOPS` (`937 MHz`, 3.79× Stock)** | **`0`** |

### Live App Verification (KaosGFX Root Mode, No-VNDK AOSP Closure)
- **ANGLE OFF**: `dev.kaos.kaosgfx.spike.vkprobe` and `de.saschawillems.vulkancapsviewer` loaded carrier Adreno GLES (`libGLESv2_adreno.so`) + `kaos-customgpu-f7` (`Turnip Adreno (TM) 825`, `1.4.370`, `Using IMapper v5 stable-C API via SP-HAL`) with `0` tombstones and `0` KGSL faults.
- **ANGLE ON**: `dev.kaos.kaosgfx.spike.vkprobe` and **3DMark** (`com.futuremark.dmandroid.application`) ran ANGLE over `Vulkan 1.4.370 (Turnip Adreno (TM) 825 (0x44030000))` + `Using IMapper v5 stable-C API via SP-HAL` with active UBWC swapchain layout collapsing, zero `tu_BindImageMemory2` `SIGSEGV`, `0` tombstones, and `0` KGSL faults.

---

## Build Instructions

From the monorepo root `kaos-customgpu`:

```bash
./f7/build.sh
```

Output package: `dist/kaos-customgpu-f7.zip` (`libvulkan_freedreno.so` + `meta.json`).

---

## Usage with KaosGFX

1. Push `dist/kaos-customgpu-f7.zip` to `/sdcard/Download/KaosGFX/kaos-customgpu-f7.zip` or import it in KaosGFX.
2. KaosGFX automatically recognizes `kaos-customgpu-f7` as compatible with **Adreno 825** (`AdrenoGen.A8XX`).
3. On no-VNDK Android 15/16 AOSP ROMs (`ro.vndk.version=""`), ensure KaosGFX includes `/system/etc/llndk.libraries.txt` exclusion handling and `libmapperutils.so` / `libdmabufheap.so` staging when running Root Mode with ANGLE OFF.
4. Configure per-app options (Max GPU Clocks / KGSL Power Hint, On-Disk Shader Cache, Concurrent Binning, etc.) directly in KaosGFX's **Turnip Performance & Compatibility** panel (written to `<carrier>/lib/arm64/kaosgfx_tuning.conf`), or override via env vars such as `TU_KGSL_PWR_HINT=1`.

## Subdirectory Structure

- [`build.sh`](build.sh) — macOS & Linux NDK r29 cross-build script
- [`patches/apply_f7_patches.py`](patches/apply_f7_patches.py) — Poco F7 Adreno 825 + QtiMapper5 YUV/NV21 + NDK r29 patches (shared runtime tuning, shader cache & KGSL IB chunking in [`../patches/kaos/apply_kaos_perf.py`](../patches/kaos/apply_kaos_perf.py))
- [`AILog.md`](AILog.md) — Engineering forensics, benchmarks, issues & verification log
