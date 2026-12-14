# kaos-customgpu-x60

Device-specific Mesa Turnip Vulkan driver fork calibrated and verified for the **Vivo X60 5G** (**Adreno 650 v3** / `SM8250` / `kona` / Android 14).

Built on top of [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (`1d4a3f2`) and Mesa `main` (`16542c5a33`), targeting SM8250's Vendor API 30 (`mapper@4.0` / `libgrallocutils.so`) stack, QTI UBWC swapchain compatibility (`0x10000300`), `NV21` (`0x113`) / `NV12` AHB support, A6xx LRZ & KGSL stability fixes, and optional `TU_KGSL_PWR_HINT=1` max-power clock locking.

---

## Hardware & System Profile (Vivo X60 5G `V2045`)

| Component | Observed Value |
|---|---|
| Device / SoC | Vivo X60 5G IN (`V2045` / `PD2046F_EX_A_9.71.20`) • `SM8250` (`kona`) |
| GPU / Chip ID | Qualcomm **Adreno 650 v3** (`0x06050002`, `speed_bin=2`) |
| GMEM / UBWC | `1152 KiB` (`0x120000`), `highest_bank_bit=15`, `min_access_length=32`, `ubwc_mode=4` |
| Kernel & Clocks | `4.19.152-perf+` • 7 GPU OPPs `305–670 MHz` (`default_pwrlevel=6`, `thermal_pwrlevel=0`, `msm-adreno-tz`) |
| OS & Gralloc | Android 14 (`SDK 34`) over Vendor API `30` (VNDK `30`), HIDL `mapper@4.0`, `libgrallocutils.so` (`numFds=2, numInts=23`) |
| GLES / Root | Native Adreno GLES (no `com.android.angle`), RAM-only `Ka0SRooT` (`/product/bin/vsu` + `/data/adb/axeron/bin/resetprop`) |

---

## Key Device-Specific Changes

All Vivo X60 patches are applied by [`build.sh`](build.sh):

- **Direct QTI Gralloc 4 Backend ([`u_gralloc_qtigralloc.c`](patches/qtigralloc/u_gralloc_qtigralloc.c))**:
  - Works on Vendor API 30 where AIDL `AIMapper 5` is absent and `-Dandroid-stub=true` disables Mesa's HIDL `mapper4` C++ backend.
  - Parses Vivo X60's verified 23-int `'gmsm'` `private_handle_t` (`numInts >= 20`), UBWC flags (`0x08000000 | 0x40000000`), and `libqdMetaData.so` `COLOR_METADATA` validity byte (`meta[0x73c5]`).
  - Maps `0x113` (`QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_ADRENO`, GPU-sampled `Y8Cb8Cr8_420`) and `0x114` to `DRM_FORMAT_NV21`, and `0x23`/`0x102`/`0x109`/`VENUS` formats to `DRM_FORMAT_NV12`.
- **Vulkan Android `NV21` / `YUV420` & QTI UBWC `0x10000300` ([`apply_x60_patches.py`](patches/apply_x60_patches.py))**:
  - Maps `DRM_FORMAT_YUV420` to `VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM` and `DRM_FORMAT_NV21` to `VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` with R↔B `samplerYcbcrConversionComponents` swizzle.
  - Enables `0x10000000` QTI UBWC AHB swapchain usage hint on `A6XX`, matching stock `vulkan.adreno.so`.
- **A6xx Stability & Compatibility Stack**: Includes `0001-tu-a6xx-disable-d32s8-lrz-fast-clear.patch`, `0002-kgsl-context-recovery.patch`, `tu-vauzi-mutable-ubwc.patch`, and `0003-re-engine-a6xx-a7xx-gen1.patch`.
- **Shared Performance, Shader Cache & KGSL IB Chunking Stack ([`../patches/kaos/apply_kaos_perf.py`](../patches/kaos/apply_kaos_perf.py))**:
  - **KGSL Large-Submit IB Chunking**: Automatically chunks `IOCTL_KGSL_GPU_COMMAND` submits `> 1024` IBs into sequential in-order submissions to avoid KGSL `KGSL_MAX_NUMIBS` `-EINVAL` → `VK_ERROR_DEVICE_LOST` aborts.
  - **Auto Android On-Disk Shader Cache**: Persists Turnip shader pipelines in `/data/user/<user_id>/<pkg>/cache/mesa_shader_cache/` for app UIDs `>= 10000`.
  - **SELinux-Safe Per-App Runtime Tuning (`kaos_tuning.c`)**: Reads `env` → `<carrier>/lib/arm64/kaosgfx_tuning.conf` (via `dladdr()`) → `/sdcard/Android/data/<pkg>/files/kaosgfx/` → built-in profiles, supporting runtime `pwr_hint` (`KGSL_CONTEXT_PWR_CONSTRAINT` + `KGSL_CONSTRAINT_PWR_MAX` locking Adreno 650 at `670 MHz`), disk cache, cached-coherent, subgroup 64, and device-local-only toggles.
- **Android 14 Target (`SDK 34`) + NDK r29 Fixes**: Built cleanly with `aarch64-linux-android34-clang` and `-Dplatform-sdk-version=34`.

---

## Verified On-Device Benchmarks (Vivo X60 `9631538781000E2`)

Measured with [`../tools/vk_bench_verify.c`](../tools/vk_bench_verify.c) (`--iters 300 --comp-loops 512`):

| Driver Arm | Vulkan API | Gralloc / UBWC `0x10000300` | AHB (`UBWC` / `LINEAR` / `YUV420`) | Gfx (`pass/s` / Clock) | Compute (`GFLOPS` / Clock) | KGSL Faults |
|---|---|---|---|---|---|---|
| Stock Qualcomm (`Adreno 650`) | `1.1.128` | Stock / **YES** | **PASS / PASS / PASS** | `2736.0/s` (`400 MHz`) | `195.20 GFLOPS` (`525 MHz`) | `0` |
| `Turnip-Rutabaga-v3` | `1.3.359` | Fallback / NO (`0x300`) | PASS / PASS / **FAIL** (`-1000072003`) | `3375.0/s` (`400 MHz`) | `245.76 GFLOPS` (`670 MHz`) | `0` |
| `MrPurple-T31v2` | `1.3.368` | Fallback / NO (`0x300`) | PASS / PASS / **FAIL** (`-1000072003`) | `2231.8/s` (`400 MHz`) | `212.47 GFLOPS` (`525 MHz`) | `0` |
| **`kaos-customgpu-x60` (Default)** | **`1.3.370`** | **`QTI Gralloc4 Direct` / YES** | **PASS / PASS / PASS** | `2821.1/s` (`400 MHz`) | `203.57 GFLOPS` (`441 MHz`) | **`0`** |
| **`kaos-customgpu-x60` (`TU_KGSL_PWR_HINT=1`)** | **`1.3.370`** | **`QTI Gralloc4 Direct` / YES** | **PASS / PASS / PASS** | **`5560.8/s` (`670 MHz`, 2.03× Stock)** | **`321.61 GFLOPS` (`670 MHz`, 1.65× Stock)** | **`0`** |

### Live Root Mode Verification (KaosGFX + `Ka0SRooT`)
Verified across unpatched `dev.kaos.kaosgfx.spike.vkprobe`, `de.saschawillems.vulkancapsviewer`, and **3DMark** (`com.futuremark.dmandroid.application`) using the `com.google.android.apps.wellbeing` 23-lib VNDK 30 GLES closure:
- All 3 apps loaded carrier `libGLESv2_adreno.so` alongside `kaos-customgpu-x60` (`Turnip Adreno (TM) 650`, `1.3.370`, `Using QTI Gralloc4 direct backend (kaos-customgpu-x60)`).
- `0` new tombstones and `0` KGSL faults in `dmesg`.

---

## Build Instructions

From the monorepo root `kaos-customgpu`:

```bash
./x60/build.sh
```

Output package: `dist/kaos-customgpu-x60.zip` (`libvulkan_freedreno.so` + `meta.json`).

---

## Usage with KaosGFX

1. Push `dist/kaos-customgpu-x60.zip` to `/sdcard/Download/KaosGFX/kaos-customgpu-x60.zip` or import it in KaosGFX.
2. KaosGFX automatically recognizes `kaos-customgpu-x60` as explicit for **Adreno 650** (`AdrenoGen.A6XX`).
3. Apply to any game via KaosGFX Root Mode (`Ka0SRooT`, native Adreno GLES automatically used since ANGLE is absent on Vivo X60).
4. Configure per-app options (Max GPU Clocks / KGSL Power Hint, On-Disk Shader Cache, etc.) directly in KaosGFX's **Turnip Performance & Compatibility** panel (written to `<carrier>/lib/arm64/kaosgfx_tuning.conf`), or override via env vars such as `TU_KGSL_PWR_HINT=1`.

## Subdirectory Structure

- [`build.sh`](build.sh) — macOS & Linux NDK r29 cross-build script (Android 14 / SDK 34)
- [`patches/add_qtigralloc4_backend.py`](patches/add_qtigralloc4_backend.py) — Installs the direct QTI Gralloc 4 backend into Mesa
- [`patches/qtigralloc/u_gralloc_qtigralloc.c`](patches/qtigralloc/u_gralloc_qtigralloc.c) — Direct SM8250 QTI Gralloc 4 backend (23-int handle + `NV21`)
- [`patches/apply_x60_patches.py`](patches/apply_x60_patches.py) — Adreno 650 UBWC + `NV21`/`YUV420` + NDK r29 patches (shared runtime tuning, shader cache & KGSL IB chunking in [`../patches/kaos/apply_kaos_perf.py`](../patches/kaos/apply_kaos_perf.py))
- [`AILog.md`](AILog.md) — Engineering forensics, benchmarks, issues & verification log
