# AILog: `kaos-customgpu-x60`

## Project Goal
Build, calibrate, benchmark, and verify a device-specific custom Mesa Turnip Vulkan fork (**`kaos-customgpu-x60`**) for the **Vivo X60 5G** (`V2045`, Qualcomm `SM8250` / `kona`, **Adreno 650 v3**, Android 14 SDK 34 over Vendor API 30 / VNDK 30, kernel `4.19.152-perf+`, custom RAM-only temp root `Ka0SRooT` via `/product/bin/vsu` & `/data/adb/axeron/bin/resetprop`).

---

## Findings

1. **Hardware, Kernel & KGSL Profile (Live Vivo X60 `9631538781000E2`)**:
   - **GPU**: Adreno 650 v3 (`chip_id = 0x06050002`, `speed_bin = 2`)
   - **Geometry / Memory Config**: `gmem_size = 0x120000` (`1152 KiB`), `highest_bank_bit = 15`, `device_bitness = 48`, `min_access_length = 32`, `ubwc_mode = 4`, `SECURE_CTXT_SUPPORT = 1`
   - **Feature Support**: `IOCOHERENT` stripped by kernel (`0x100c0000`), `IOCTL_KGSL_TIMELINE_CREATE` supported (`rc=0`), `LPAC/RAYTRACING/FASTBLEND/AQE` unsupported (`rc=-1` on 4.19)
   - **Clock Table & Thermals**: Kernel `4.19.152-perf+`, 7 GPU OPPs `305..670 MHz` (`default_pwrlevel=6`, `thermal_pwrlevel=0`, governor `msm-adreno-tz`), thermal zones `gpuss-0-usr` and `skin-therm-usr`.
   - **Power Constraint IOCTL (`kallsyms` & kernel `Image`)**: `adreno_drawctxt_create` (`0x7d92d0`), `kgsl_pwrctrl_set_constraint` (`0x7bd258`), `adreno_set_constraint` (`0x804660`) are compiled into kernel `4.19.152-perf+` and accept the identical `KGSL_CONTEXT_PWR_CONSTRAINT` + `IOCTL_KGSL_SETPROPERTY` (`KGSL_PROP_PWR_CONSTRAINT` / `KGSL_CONSTRAINT_PWRLEVEL` / `KGSL_CONSTRAINT_PWR_MAX`) path.

2. **Vendor API 30 (`mapper@4.0` + `libgrallocutils.so`) & YUV420 (`0x113` -> `NV21`) Forensics**:
   - Vivo X60 ships VNDK 30 (`/apex/com.android.vndk.v30/etc/{llndk,vndksp}.libraries.30.txt`), HIDL `/vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl-qti-display.so`, and `/vendor/lib64/gralloc.kona.so` (`AIMapper 5` is absent, and `-Dandroid-stub=true` disables Mesa's HIDL `mapper4` C++ backend).
   - Community Turnip zips (`Turnip-Rutabaga-v3.zip`, `turnip_mrpurple_T31v2-toasted.adpkg.zip`) fell back to `Using fallback gralloc implementation`, reported `androidHardwareBufferUsage=0x300` (`UBWC_0x10000000=NO`), and failed `AHB[YUV420_NV12]` with `VK_ERROR_INVALID_EXTERNAL_HANDLE` (`-1000072003`) (`unsupported YUV format, native = 23, chroma_order = YCrCb, chroma_step = 2`).
   - Stock Qualcomm `Adreno 650` (`1.1.128`) advertises `androidHardwareBufferUsage=0x10000300` (`UBWC_0x10000000=YES`).
   - **`kgsl_ahb_probe` + Disassembly of `/vendor/lib64/libgrallocutils.so` & `/vendor/lib64/libqdMetaData.so`**:
     - Vivo X60 `private_handle_t` has `version=12`, `numFds=2`, **`numInts=23`** (smaller than iQOO 12's `numInts >= 26`!).
     - Magic `int[0] = 0x676d736d` (`'gmsm'`), `flags` (`int[1]`): `0x08000000` (`UBWC_ALIGNED`), aligned `width` (`int[2]`), `height` (`int[3]`), `format` (`int[6]`), `layer_count` (`int[8]`), `size` (`int[13]`), `offset` (`int[14]`).
     - GPU-sampled `AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420` (`0x23`) allocates internal format `0x113` (`QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_ADRENO`), which `libgrallocutils.so::GetDRMFormat` (`0xbcf0`..`0xbd34`) and `MrPurple` runtime probing confirm is **2-plane `NV21`** (`YCrCb`, `chroma_step=2`), NOT `NV12`!
     - `libqdMetaData.so::getMetaDataValue` (`0x442c`..`0x45d4`) validates `COLOR_METADATA` (`key=0x2`) via byte **`meta[0x73c5] != 0`** before reading `struct ColorMetaData` at `meta + 0x28`.

---

## Steps Taken

1. **Created `/Users/kaos/Projects/kaos-customgpu-x60` & Built `dist/kaos-customgpu-x60.zip`**:
   - Initialized from `StevenMXZ/Adreno-Tools-Drivers` (`1d4a3f2`) + Mesa `16542c5a33ebdc5ec67b525631918e8b551afe98` with isolated `.venv`.
   - Built Direct QTI Gralloc 4 backend ([`x60/patches/qtigralloc/u_gralloc_qtigralloc.c`](patches/qtigralloc/u_gralloc_qtigralloc.c)) wired via [`x60/patches/add_qtigralloc4_backend.py`](patches/add_qtigralloc4_backend.py) supporting `numInts >= 20`, `0x113`/`0x114` -> `DRM_FORMAT_NV21`, `0x23`/`0x102`/`0x109`/`VENUS` -> `DRM_FORMAT_NV12`, `0x08000000 | 0x40000000` UBWC detection, and `meta[0x73c5]` `COLOR_METADATA` validity gating.
   - Created [`x60/patches/apply_x60_patches.py`](patches/apply_x60_patches.py): opt-in `TU_KGSL_PWR_HINT=1`, `driverInfo` (`kaos-customgpu-x60`), QTI UBWC `0x10000000ull` hint enabled on `A6XX`, `vk_android.c` `DRM_FORMAT_NV21` (with R<->B `samplerYcbcrConversionComponents` swizzle) + `DRM_FORMAT_YUV420`, and NDK r29 build fixes.
   - Created [`x60/build.sh`](build.sh) targeting **Android 14 SDK 34** (`aarch64-linux-android34-clang`, `-Dplatform-sdk-version=34`), applying `fix_gralloc_flushall.py`, `add_qtigralloc4_backend.py`, `add_ubwc_swapchain_usage.py`, `0001-tu-a6xx-disable-d32s8-lrz-fast-clear.patch`, `0002-kgsl-context-recovery.patch`, `tu-vauzi-mutable-ubwc.patch`, `0003-re-engine-a6xx-a7xx-gen1.patch`, and `apply_x60_patches.py`.
   - Packaged `dist/kaos-customgpu-x60.zip` (`2,643,973` bytes, `sha256` `c5b1369c44404c9aab14021f6225b64e09b65161f3f75eb228ed01e7a7a23a78`, clean NDK `DT_NEEDED`).

2. **5-Way A/B Benchmark & AHB Verification on `9631538781000E2`** (`--iters 300 --comp-loops 512`):
   - **Stock Qualcomm `Adreno 650` (`1.1.128`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, all 3 AHB `PASS`, Gfx `438.60 ms` (`2736.0 pass/s` @ `400 MHz`), Comp `330.04 ms` (`195.20 GFLOPS` @ `525 MHz`), `0` KGSL faults.
   - **`Turnip-Rutabaga-v3` (`1.3.359`)**: `RUN_RC=1`, UBWC `0x300 (NO)`, fallback gralloc, `YUV420_NV12 FAIL (-1000072003)`, Gfx `355.55 ms` (`3375.0/s` @ `400 MHz`), Comp `262.14 ms` (`245.76 GFLOPS` @ `670 MHz`).
   - **`MrPurple-T31v2` (`1.3.368`)**: `RUN_RC=1`, UBWC `0x300 (NO)`, fallback gralloc, `YUV420_NV12 FAIL (-1000072003)`, Gfx `537.69 ms` (`2231.8/s` @ `400 MHz`), Comp `303.22 ms` (`212.47 GFLOPS` @ `525 MHz`).
   - **`kaos-customgpu-x60` DEFAULT (`1.3.370`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, `Using QTI Gralloc4 direct backend (kaos-customgpu-x60)`, **all 3 AHB `PASS`**, Gfx `425.37 ms` (`2821.1 pass/s` @ `400 MHz`), Comp `316.48 ms` (`203.57 GFLOPS` @ `441 MHz`), `0` KGSL faults.
   - **`kaos-customgpu-x60` `TU_KGSL_PWR_HINT=1` (`1.3.370`)**: `RUN_RC=0`, UBWC `0x10000300 (YES)`, `Using QTI Gralloc4 direct backend (kaos-customgpu-x60)`, `kaos-customgpu-x60: TU_KGSL_PWR_HINT enabled for ctx 28`, **all 3 AHB `PASS`**, Gfx **`215.80 ms` (`5560.8 pass/s` @ `670 MHz` — 2.03x Stock)**, Comp **`200.32 ms` (`321.61 GFLOPS` @ `670 MHz` — 1.65x Stock)**, `0` KGSL faults.

3. **Live Root Mode Verification (`com.google.android.apps.wellbeing`, 23-lib VNDK 30 GLES closure, native Adreno GLES)**:
   - Launched unpatched `dev.kaos.kaosgfx.spike.vkprobe` (`PID 14295`), `de.saschawillems.vulkancapsviewer` (`PID 14296`), and 3DMark (`com.futuremark.dmandroid.application`, `PID 29634`):
     - All 3 stayed running cleanly (`Load updated gl driver.`, carrier `libGLESv2_adreno.so`), logged `Using QTI Gralloc4 direct backend (kaos-customgpu-x60)`, and enumerated `Turnip Adreno (TM) 650 (kaos-customgpu-x60 (Mesa 27.0.0-devel (git-16542c5a33)))`, API `1.3.370`.
     - `0` new tombstones (`tombstone_31` untouched), `0` KGSL kernel faults.
   - Restored Vivo X60 cleanly (`ro.gfx.driver.0=''`, `updatable_driver_production_opt_in_apps='null'`, clean `wellbeing/lib/arm64`), updated `KaosGFX` & `vkprobe` installed, `/sdcard/Download/KaosGFX/kaos-customgpu-x60.zip` staged (`sha256` verified).

---

## Issues & Fixes Log
1. **iQOO 12 `numInts >= 26` check rejects Vivo X60 `private_handle_t`**:
   - *Finding*: Live `kgsl_ahb_probe` showed Vivo X60 `private_handle_t` has `numInts = 23`.
   - *Fix*: Lowered threshold to `nh->numInts < 20`.
2. **SM8250 `0x113` YUV420 format is `NV21`, not `NV12`**:
   - *Finding*: `0x23` (`Y8Cb8Cr8_420`) with GPU sampled usage allocates internal format `0x113` (`YCrCb`, Cr-first).
   - *Fix*: Mapped `0x113`/`0x114` -> `DRM_FORMAT_NV21` in `u_gralloc_qtigralloc.c` and added `DRM_FORMAT_NV21` (with R<->B swizzle) in `vk_android.c`.

---

## Progress
- **2026-12-14 (Monorepo & Shared Perf Stack Update)**:
  - Consolidated under `kaos-customgpu/x60/` and wired shared `../patches/kaos/apply_kaos_perf.py --target x60` into `x60/build.sh` (deduplicating `TU_KGSL_PWR_HINT` from `x60/patches/apply_x60_patches.py`), adding SELinux-safe `<carrier>/lib/arm64/kaosgfx_tuning.conf` runtime tuning, auto Android on-disk shader cache, and KGSL `> 1024` IB submit chunking.
  - Rebuilt `dist/kaos-customgpu-x60.zip` (`2.5M`, Android 14 SDK 34) cleanly via `./build_all.sh f7 x60` with verified `DT_NEEDED`, `kaosgfx_tuning.conf`, `TU_KGSL_PWR_HINT`, and KGSL IB chunking symbols.
- **Status**: Complete, verified, and pushed to `origin/main`.
