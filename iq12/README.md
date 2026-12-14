# kaos-customgpu-iq12

Custom **Mesa Turnip (Freedreno)** Vulkan driver fork calibrated specifically for the **iQOO 12 (`I2220` / `SM8650` / Adreno 750v2 `0x43051401`)** running **Android 16 (SDK 36)** over **Vendor API 34**.

Forked from [StevenMXZ/Adreno-Tools-Drivers](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (`A8xx` branch) and built against upstream Mesa `main` (27.0.0-devel, `16542c5a33`).

## Device-Specific Engineering Fixes

1. **Direct QTI Gralloc 4 Backend ([`u_gralloc_qtigralloc.c`](patches/qtigralloc/u_gralloc_qtigralloc.c))**
   - iQOO 12 runs Android 16 over Vendor API 34 (`android.hardware.graphics.mapper@4.0-impl-qti-display.so` only — no AIDL AIMapper 5).
   - Standard Android `-Dandroid-stub=true` Turnip builds fall back to `u_gralloc_fallback.c`, breaking `Y8Cb8Cr8_420` (`NV12`) AHB property resolution and losing dataspace metadata.
   - `u_gralloc_qtigralloc.c` directly decodes `qtigralloc::private_handle_t` and `fd_metadata` with zero HIDL/`libui` dependencies (works in both Root Mode and Shizuku Mode).
2. **Elimination of `CP: AHB bus error` on `0x8e00..0x8eff` Registers ([`apply_iqoo12_patches.py`](patches/apply_iqoo12_patches.py))**
   - Upstream Turnip writes `RB_CCU_CNTL` (`0x8e07`), `RB_RBP_CNTL` (`0x8e01`), `RB_DBG_ECO_CNTL` (`0x8e04`), and `RB_CCU_DBG_ECO_CNTL` (`0x8e06`) while `CP_SET_THREAD_BOTH` or `bv` preamble mode is active, triggering hundreds of `CP: AHB bus error` kernel interrupts per second on Adreno 750 KGSL.
   - Bracketing these `RB` (`pipe_br`) register writes in `CP_SET_THREAD_BR` (and skipping on `bv=true`) cuts kernel `CP: AHB bus error` interrupts to **0**.
3. **QTI UBWC Swapchain Usage (`0x10000000`) & Mutable UBWC on `A7XX`**
   - Extends `StevenMXZ`'s `add_ubwc_swapchain_usage.py` gating so `Adreno 750` advertises `0x10000300` (`GRALLOC_USAGE_PRIVATE_ALLOC_UBWC`) to SurfaceFlinger/ANGLE swapchains and preserves UBWC/tiling on `VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT` targets.
4. **Android 16 Deferred Swapchain Binding & Sync Fixes**
   - Mesa 27.0 `main` carries `tu_android_get_wsi_memory()` (`tu_BindImageMemory2` with `VkNativeBufferANDROID`) and MR 44838 (`kgsl_syncobj_merge`), eliminating `AcquireNextImageKHR -> tu_BindImageMemory2` `SIGSEGV` crashes under ANGLE/HWUI.
5. **KGSL Context Recovery for Gen 7 (`A750`) & Opt-In `TU_KGSL_PWR_HINT=1`**
   - Extends KGSL context recovery to `fd_dev_gen == 7`, and provides opt-in `TU_KGSL_PWR_HINT=1` (`KGSL_CONTEXT_PWR_CONSTRAINT` in `IOCTL_KGSL_DRAWCTXT_CREATE` + `KGSL_CONSTRAINT_PWR_MAX` via `IOCTL_KGSL_SETPROPERTY`) to lock KGSL OPP up to **903 MHz** for compute/rendering workloads without hurting idle thermals when disabled.

## Empirical A/B Verification (`../tools/vk_bench_verify.c`)

Measured live on iQOO 12 (`SM8650`, `Android 16`, `--iters 300 --comp-loops 512`, live `/sys/class/kgsl/kgsl-3d0/clock_mhz` telemetry):

| Driver | Vulkan API | UBWC Usage Flag | `YUV420_NV12` AHB | Gfx Mutable UBWC (1200 passes) | Compute FMA | `dmesg` AHB Bus Errors |
|---|---|---|---|---|---|---|
| Stock Qualcomm `0762.36` | `1.3.128` | `0x10000300` | PASS | `472.12 ms` (`2541.7/s`, `231 MHz`) | `198.16 GFLOPS` (`231 MHz`) | `0` |
| `Turnip_v26.0.0_R3_CB_Perf_Fix` | `1.4.330` | `0x300` (No UBWC) | **FAIL** (`-1000072003`) | `488.24 ms` (`2457.8/s`, `231 MHz`) | `193.99 GFLOPS` (`231 MHz`) | `10` |
| `kaos-customgpu-iq12` (Default) | `1.4.370` | `0x10000300` | PASS | `486.22 ms` (`2468.0/s`, `231 MHz`) | `199.46 GFLOPS` (`231 MHz`) | `0` |
| **`kaos-customgpu-iq12` (`TU_KGSL_PWR_HINT=1`)** | **`1.4.370`** | **`0x10000300`** | **PASS** | **`162.91 ms` (`7366.1/s`, `903 MHz`)** | **`648.29 GFLOPS` (`903 MHz`)** | **`0`** |

## Build & Installation

From the monorepo root `kaos-customgpu`:

```bash
./iq12/build.sh
```

Output package: `dist/kaos-customgpu-iq12.zip` (`Vulkan 1.4.370`, `DT_NEEDED`: `libhardware.so`, `liblog.so`, `libnativewindow.so`, `libsync.so`, `libm.so`, `libz.so`, `libdl.so`, `libc.so` only).

### Deploy with KaosGFX

```bash
adb push dist/kaos-customgpu-iq12.zip /sdcard/Download/KaosGFX/kaos-customgpu-iq12.zip
```

Select `kaos-customgpu-iq12` inside KaosGFX (Root Mode works with both ANGLE OFF and ANGLE ON).

## Subdirectory Structure

- [`build.sh`](build.sh) — macOS & Linux NDK r29 cross-build script
- [`patches/`](patches) — Direct QTI Gralloc 4 backend (`u_gralloc_qtigralloc.c`) & iQOO 12 kernel/UBWC patches (`apply_iqoo12_patches.py`)
- [`AILog.md`](AILog.md) — Full hardware calibration, kernel disassembly, and verification log
