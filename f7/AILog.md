# AILog: `kaos-customgpu-f7`

## Project Goal
Build, calibrate, benchmark, and verify a device-specific custom Mesa Turnip Vulkan fork (**`kaos-customgpu-f7`**) for the **Poco F7** (`25053PC47I`, codename `onyx`, Qualcomm `SM8735` / `sun`, **Adreno 825**, Android 16 AOSP SDK 36 over Vendor API `202404`, permanent KernelSU root).

---

## Findings

1. **Hardware, Kernel & KGSL Profile (Live Poco F7 `73ccb990`)**:
   - **GPU**: Adreno 825 (`chip_id = 0x44030000`, `speed_bin = 242`)
   - **Geometry / Memory Config**: `gmem_size = 0x260000` (`2432 KiB`), `highest_bank_bit = 16`, `min_access_length = 32`, `ubwc_mode = 5` (`KGSL_UBWC_5_0`), `UCHE_GMEM_VADDR = 0x4000000`
   - **Feature Bits**: `LPAC=1`, `RAYTRACING=1`, `FASTBLEND=1`, `AQE=1`, `IOCOHERENT` stripped (`0x100c0000`), `TIMELINE_CREATE` supported (`rc=0`)
   - **Clock Table & Thermals**: Kernel `6.6.138-Darkness`, 11 GPU OPPs `264..1150 MHz` (`thermal_pwrlevel=3` caps at `937 MHz`), thermal sensors `gpu-0`..`gpu-5`.
   - **Power Constraint IOCTL (`msm_kgsl.ko::adreno_drawobj_set_constraint` @ `0x74074`)**: Uses `KGSL_CONTEXT_PWR_CONSTRAINT` (`0x800`) + `IOCTL_KGSL_SETPROPERTY` (`KGSL_PROP_PWR_CONSTRAINT` / `KGSL_CONSTRAINT_PWRLEVEL` / `KGSL_CONSTRAINT_PWR_MAX`). Without setting `KGSL_CONTEXT_PWR_CONSTRAINT` at `DRAWCTXT_CREATE` time and calling `SETPROPERTY` afterward (or without an equivalent power hint), Turnip defaults to low devfreq OPP (`264–510 MHz` in our synthetic workloads) instead of ramping to `937 MHz`.

2. **AOSP No-VNDK + `QtiMapper5` (`AIMapper 5`) Forensics**:
   - Poco F7 runs Android 16 AOSP (`SDK 36`) on Vendor API `202404` with `ro.vndk.version=""` (no VNDK APEX present; LLNDK libs are declared in `/system/etc/llndk.libraries.txt`).
   - `/vendor/lib64/hw/mapper.qti.so` exports `AIMapper_loadIMapper` (`QtiMapper5`).
   - Community Turnip zips (`Turnip_Gen8_V38`, `a8xx-turnip-gen8-sync-V29`) fell back to `Using fallback gralloc implementation`, reported `androidHardwareBufferUsage=0x300` (`UBWC_0x10000000=NO`), and failed `AHB[YUV420_NV12]` with `VK_ERROR_INVALID_EXTERNAL_HANDLE` (`-1000072003`).
   - Stock Qualcomm `Adreno 825` (`1.3.284`) advertises `androidHardwareBufferUsage=0x10000300` (`UBWC_0x10000000=YES`).

3. **`QtiMapper5` YUV420 Layout & SELinux / `vk_android.c` Findings**:
   - **SELinux directory read**: Sandboxed AOSP apps can hit `opendir("/vendor/lib64/hw")` denials when discovering `mapper.qti.so` unless loaded directly via SP-HAL (`sphal("mapper.qti.so")` / `sphal("hw/mapper.qti.so")`).
   - **YUV420 (`hal_format = 0x23`)**: `kgsl_ahb_probe` showed `QtiMapper5` returns `fourcc = 0` for `AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420` (`0x23`) and lays out 2 planes inside `handle->data[0]` with `handle->data[1]` carrying Qualcomm `fd_metadata`:
     - Plane 0: `Y` (`offset = 0`)
     - Plane 1: interleaved `Cr=4 @ bit 0`, `Cb=2 @ bit 8` (`sampleIncrement = 16`, `offset = 983040`) -> `DRM_FORMAT_NV21` (`0x3132564e` = `825382478`).
   - **Upstream Mesa `u_gralloc_aimapper.c` & `vk_android.c` Gaps**:
     - `u_gralloc_aimapper.c` assigned `out->fds[i] = hnd->handle->data[i]` whenever `numFds >= num_planes`, erroneously binding Qualcomm `data[1]` (`fd_metadata`) as chroma plane 1 instead of `data[0]`.
     - `u_gralloc_aimapper.c` failed early on `fourcc == 0` instead of deriving `NV12`/`NV21`/`YUV420`/`YVU420`/`P010` from AIDL `SMT_PLANE_LAYOUTS` components (`Y=1`, `CB=2`, `CR=4`).
     - `u_gralloc_aimapper.c` allowed the 1-plane RGB UBWC collapse without guarding `!is_yuv`.
     - `src/vulkan/runtime/vk_android.c` (`get_ahb_buffer_format_properties2`) lacked `case DRM_FORMAT_NV21:` and `case DRM_FORMAT_YUV420:`, failing with `Unsupported external DRM format: 825382478`.

4. **Crash Forensics Prior to Custom Driver**:
   - Existing `tombstone_07` on `73ccb990` showed 3DMark (`com.futuremark.dmandroid.application`) hitting `tu_BindImageMemory2` `SIGSEGV` at offset `0x70` with older Android 16 Turnip builds; `vulkancapsviewer` previously aborted under Root Mode (`couldn't find an OpenGL ES implementation`) when GLES / QTI no-VNDK closure libraries were missing from the carrier namespace.

---

## Steps Taken

1. **Repository & Build Environment Setup**:
   - Initialized `/Users/kaos/Projects/kaos-customgpu-f7` from `StevenMXZ/Adreno-Tools-Drivers` (`1d4a3f2`, `a8xx-patched` stack).
   - Configured isolated `.venv` (`mako`, `pyyaml`, `packaging`) and local Mesa `main` (`16542c5a33ebdc5ec67b525631918e8b551afe98`) inside `turnip_workdir/mesa`.
   - Added on-device probe & verification tools under `tools/` (`msm_kgsl.h`, `kgsl_ahb_probe.c`, `vk_bench_verify.c`).

2. **Created `f7/patches/apply_f7_patches.py` & `f7/build.sh`**:
   - Applied base `a8xx-patched` stack (`fix_gralloc_flushall.py`, `add_aimapper_gralloc.py`, `add_ubwc_swapchain_usage.py`, `0002-kgsl-context-recovery.patch`, `tu-vauzi-mutable-ubwc.patch`, `a8xx/0001-device-compatibility.patch`, `apply_a8xx_gpus.py`, `a8xx_gpu_ids.py`, `a8xx/mesh-and-compute/*.patch`, `a8xx/0002-scope-pipeline-and-mesh-to-a8xx.patch`, `restore_gen8_profiles.py`, `apply_a8xx_cat4_rpt.py`, `a8xx_resolve_cr_cntl.py`, `a8xx_lrz_color_mask.py`).
   - Added Poco F7 patch layer in `f7/patches/apply_f7_patches.py`:
     - Direct SP-HAL `mapper.qti.so` / `hw/mapper.qti.so` lookup before `opendir`.
     - AIDL `SMT_PLANE_LAYOUTS` YUV FourCC derivation (`NV12`/`NV21`/`YUV420`/`YVU420`/`P010`), `!is_yuv` RGB UBWC collapse guard, and non-disjoint `fd_index` tracking.
     - `src/vulkan/runtime/vk_android.c` mapping for `DRM_FORMAT_YUV420` and `DRM_FORMAT_NV21` (`VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` + R<->B `samplerYcbcrConversionComponents` swizzle).
     - Opt-in `TU_KGSL_PWR_HINT=1` in `src/freedreno/vulkan/tu_knl_kgsl.cc`.
     - Custom `driverInfo` (`kaos-customgpu-f7 (Mesa 27.0.0-devel ...)`) in `src/freedreno/vulkan/tu_device.cc`.
     - NDK r29 `buffer_handle_t` & Clang `-Wno-gnu-empty-initializer` build compatibility fixes.
   - Built `dist/kaos-customgpu-f7.zip` (`2,676,305` bytes, sha256 `e80dedf320e12b487177b63504492e3ba1fe24f6b03cf6be316a84ff55f60af2`), verified clean `DT_NEEDED` (`libhardware.so`, `liblog.so`, `libnativewindow.so`, `libsync.so`, `libm.so`, `libz.so`, `libdl.so`, `libc.so`).

3. **5-Way A/B Benchmark & AHB Verification on `73ccb990`** (`--iters 300 --comp-loops 512`):
   - **Stock Qualcomm `Adreno 825` (`1.3.284`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, all 3 AHB `PASS`, Gfx `388.67 ms` (`3087.5 pass/s` @ `264 MHz`), Comp `296.77 ms` (`217.09 GFLOPS` @ `264 MHz`), `0` KGSL faults.
   - **`Turnip_Gen8_V38` (`1.4.363`)**: `RUN_RC=1`, UBWC `0x300 (NO)`, fallback gralloc, `YUV420_NV12 FAIL (-1000072003)`, Gfx `307.93 ms` (`3897.0 pass/s` @ `264 MHz`), Comp `195.35 ms` (`329.80 GFLOPS` @ `362 MHz`).
   - **`a8xx-turnip-gen8-sync-V29` (`1.4.353`)**: `RUN_RC=1`, UBWC `0x300 (NO)`, fallback gralloc, `YUV420_NV12 FAIL (-1000072003)`, Gfx `390.89 ms` (`3069.9 pass/s` @ `264 MHz`), Comp `215.27 ms` (`299.27 GFLOPS` @ `362 MHz`).
   - **`kaos-customgpu-f7` DEFAULT (`1.4.370`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, `Using IMapper v5 stable-C API via SP-HAL`, **all 3 AHB `PASS`** (`RGBA8_UBWC_MUTABLE`, `RGBA8_LINEAR`, `YUV420_NV12`), Gfx `420.90 ms` (`2851.1 pass/s` @ `264 MHz`), Comp `166.31 ms` (`387.37 GFLOPS` @ `510 MHz`), `0` KGSL faults.
   - **`kaos-customgpu-f7` `TU_KGSL_PWR_HINT=1` (`1.4.370`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, `Using IMapper v5 stable-C API via SP-HAL`, `kaos-customgpu-f7: TU_KGSL_PWR_HINT enabled for ctx 17`, **all 3 AHB `PASS`**, Gfx **`161.72 ms` (`7420.4 pass/s` @ `937 MHz` — 2.40x Stock)**, Comp **`78.29 ms` (`822.94 GFLOPS` @ `937 MHz` — 3.79x Stock)**, `0` KGSL faults.

4. **Live Root Mode Verification (`com.google.android.apps.wellbeing` 50-lib no-VNDK carrier closure)**:
   - **ANGLE OFF**: Launched unpatched `dev.kaos.kaosgfx.spike.vkprobe` (`PID 16020`) and `de.saschawillems.vulkancapsviewer` (`PID 16102`); both stayed running, loaded carrier `libGLESv2_adreno.so` + `Using IMapper v5 stable-C API via SP-HAL` + `Turnip Adreno (TM) 825 (kaos-customgpu-f7)` (`1.4.370`), `0` new tombstones (`tombstone_31` unchanged), `0` KGSL faults.
   - **ANGLE ON**: Launched unpatched `dev.kaos.kaosgfx.spike.vkprobe` (`PID 16774`) and 3DMark (`com.futuremark.dmandroid.application`, `PID 16859`); both ran ANGLE over `Vulkan 1.4.370 (Turnip Adreno (TM) 825 (0x44030000))` + `Using IMapper v5 stable-C API via SP-HAL` with active UBWC layout collapsing in 3DMark and zero `tu_BindImageMemory2` `SIGSEGV`, `0` new tombstones, `0` KGSL faults.
   - Restored Poco F7 to clean stock driver props (`ro.gfx.driver.0=''`, `updatable_driver_production_opt_in_apps='null'`, original `angle_gl_driver_selection_*`), with updated `KaosGFX` installed and `/sdcard/Download/KaosGFX/kaos-customgpu-f7.zip` staged (`sha256` verified identical to `dist/kaos-customgpu-f7.zip`).

---

## Issues & Fixes Log

1. **`aimapper: no fourcc from mapper and none for hal_format 35`** on `AHB[YUV420_NV12]`:
   - *Fix*: Decoded AIDL `SMT_PLANE_LAYOUTS` components (`Y=1`, `CB=2`, `CR=4`, bit offsets, `sampleIncrement`) to derive `DRM_FORMAT_NV21`/`NV12`/`YUV420`/`YVU420`/`P010`, guarded RGB UBWC collapse with `!is_yuv`, and fixed `fd_index` so Qualcomm `fd_metadata` (`data[1]`) is never bound as plane 1.
2. **`Unsupported external DRM format: 825382478` (`DRM_FORMAT_NV21`)** in `vkGetAndroidHardwareBufferPropertiesANDROID`:
   - *Fix*: Added `DRM_FORMAT_NV21` (with `VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` + R<->B chroma swizzle) and `DRM_FORMAT_YUV420` to `src/vulkan/runtime/vk_android.c` inside `f7/patches/apply_f7_patches.py`.
3. **NDK r29 / Clang 19+ errors** (`buffer_handle_t`, `-Werror=gnu-empty-initializer`):
   - *Fix*: Patched `include/android_stub/cutils/native_handle.h`, `u_gralloc_fallback.c`, `vk_android.c` casts, and stripped `-Werror=gnu-empty-initializer` in `meson.build`.

---

## Progress
- **2026-12-14 (Monorepo & Shared Perf Stack Update)**:
  - Consolidated under `kaos-customgpu/f7/` and wired shared `../patches/kaos/apply_kaos_perf.py --target f7` into `f7/build.sh` (deduplicating `TU_KGSL_PWR_HINT` from `f7/patches/apply_f7_patches.py`).
  - Disassembled Poco F7 `msm_kgsl.ko::kgsl_ioctl_gpu_command` (`0x81850`) confirming the identical `cmp w8, #0x7d0` (`KGSL_MAX_NUMIBS = 2000`) `-EINVAL` limit; `apply_kaos_perf.py` now chunks submits `> 1024` IBs, adds SELinux-safe `<carrier>/lib/arm64/kaosgfx_tuning.conf` runtime tuning, and auto-enables Android on-disk shader cache.
  - Rebuilt `dist/kaos-customgpu-f7.zip` (`2.6M`) cleanly via `./build_all.sh f7 x60` with verified `DT_NEEDED`, `kaosgfx_tuning.conf`, `TU_KGSL_PWR_HINT`, and KGSL IB chunking symbols.
- **Status**: Complete, verified, and pushed to `origin/main`.
