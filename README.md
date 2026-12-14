# kaos-customgpu

Unified monorepo housing hardware-calibrated **Mesa Turnip (Freedreno)** Vulkan driver forks for Qualcomm Adreno smartphones, built atop [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (`1d4a3f2`) and upstream Mesa `main` (`16542c5a33`), sharing a single Mesa checkout, Python `.venv`, Android calibration probes (`tools/`), and upstream patch stack (`patches/`).

---

## Supported Device Targets

| Target | Device | SoC / GPU (`chip_id`) | OS / Vendor / Gralloc | Output Package | Docs |
|---|---|---|---|---|---|
| [`iq12/`](iq12) | **iQOO 12** (`I2220`) | `SM8650` / **Adreno 750 v2** (`0x43051401`) | Android 16 (SDK 36) / Vendor API 34 / Direct QTI Gralloc 4 | `dist/kaos-customgpu-iq12.zip` (`1.4.370`) | [`iq12/README.md`](iq12/README.md) • [`iq12/AILog.md`](iq12/AILog.md) |
| [`f7/`](f7) | **Poco F7** (`25053PC47I` / `onyx`) | `SM8735` / **Adreno 825** (`0x44030000`) | Android 16 AOSP (SDK 36, no VNDK) / Vendor API `202404` / `QtiMapper5` (`AIMapper 5` SP-HAL) | `dist/kaos-customgpu-f7.zip` (`1.4.370`) | [`f7/README.md`](f7/README.md) • [`f7/AILog.md`](f7/AILog.md) |
| [`x60/`](x60) | **Vivo X60 5G** (`V2045` / `kona`) | `SM8250` / **Adreno 650 v3** (`0x06050002`) | Android 14 (SDK 34) / Vendor API 30 / Direct QTI Gralloc 4 (`numInts=23`, `NV21`) | `dist/kaos-customgpu-x60.zip` (`1.3.370` runtime) | [`x60/README.md`](x60/README.md) • [`x60/AILog.md`](x60/AILog.md) |

---

## Verified On-Device Benchmarks (`tools/vk_bench_verify.c`, `--iters 300 --comp-loops 512`)

| Device | Arm | UBWC (`0x10000300`) | AHB (`UBWC` / `LINEAR` / `YUV420`) | Gfx (`pass/s` @ Clk) | Compute (`GFLOPS` @ Clk) | KGSL Faults |
|---|---|---|---|---|---|---|
| **iQOO 12** (`A750`) | Stock Qualcomm `0762.36` | YES | PASS / PASS / PASS | `2541.7/s` (`231 MHz`) | `198.16` (`231 MHz`) | `0` |
| **iQOO 12** (`A750`) | `kaos-customgpu-iq12` (Default) | **YES** | **PASS / PASS / PASS** | `2468.0/s` (`231 MHz`) | `199.46` (`231 MHz`) | **`0`** |
| **iQOO 12** (`A750`) | **`kaos-customgpu-iq12` (`TU_KGSL_PWR_HINT=1`, `-O3`/LTO/ARMv8.6-A)** | **YES** | **PASS / PASS / PASS** | **`10314.4/s` (`903 MHz`)** | **`779.39` (`903 MHz`)** | **`0`** |
| **Poco F7** (`A825`) | Stock Qualcomm `1.3.284` | YES | PASS / PASS / PASS | `3087.5/s` (`264 MHz`) | `217.09` (`264 MHz`) | `0` |
| **Poco F7** (`A825`) | `kaos-customgpu-f7` (Default) | **YES** | **PASS / PASS / PASS** | `2851.1/s` (`264 MHz`) | `387.37` (`510 MHz`) | **`0`** |
| **Poco F7** (`A825`) | **`kaos-customgpu-f7` (`TU_KGSL_PWR_HINT=1`)** | **YES** | **PASS / PASS / PASS** | **`7420.4/s` (`937 MHz`)** | **`822.94` (`937 MHz`)** | **`0`** |
| **Vivo X60** (`A650`) | Stock Qualcomm `1.1.128` | YES | PASS / PASS / PASS | `2736.0/s` (`400 MHz`) | `195.20` (`525 MHz`) | `0` |
| **Vivo X60** (`A650`) | `kaos-customgpu-x60` (Default) | **YES** | **PASS / PASS / PASS** | `2821.1/s` (`400 MHz`) | `203.57` (`441 MHz`) | **`0`** |
| **Vivo X60** (`A650`) | **`kaos-customgpu-x60` (`TU_KGSL_PWR_HINT=1`)** | **YES** | **PASS / PASS / PASS** | **`5560.8/s` (`670 MHz`)** | **`321.61` (`670 MHz`)** | **`0`** |

---

## Build Instructions

### Prerequisites
- macOS or Linux host with Python 3 (with `mako`, `pyyaml`, `packaging` in `.venv` or PATH), `meson`, `ninja`, `bison` (`>= 3.8`), `flex`, `glslang`, `zip`, `unzip`, `pkg-config`
- Android NDK r29 (`29.0.14206865`, override via `ANDROID_NDK_ROOT`)
- Mesa checkout at `turnip_workdir/mesa` (tested at `16542c5a33ebdc5ec67b525631918e8b551afe98`)

### Build Commands
```bash
# Build an individual device driver
./iq12/build.sh
./f7/build.sh
./x60/build.sh

# Build all three sequentially (or pass specific targets)
./build_all.sh
./build_all.sh f7 x60
```

All packages are written to `dist/`:
- `dist/kaos-customgpu-iq12.zip`
- `dist/kaos-customgpu-f7.zip`
- `dist/kaos-customgpu-x60.zip`

---

## Usage with KaosGFX

Deploy any package to `/sdcard/Download/KaosGFX/` on the target device and select it in KaosGFX (`GpuSupportParser` automatically matches `kaos-customgpu-iq12` → Adreno 750, `kaos-customgpu-f7` → Adreno 825, `kaos-customgpu-x60` → Adreno 650).

### Runtime Performance & Compatibility Stack (`patches/kaos/apply_kaos_perf.py`)
All three targets are compiled with **`-O3`**, **`-Db_ndebug=true`** (strips hot-loop `assert()`), **Clang ThinLTO** (`-Db_lto=true -Db_lto_mode=thin`), and **hardware-verified SoC ISA tuning** (`-march=armv8.6-a+fp16+dotprod+rcpc+i8mm+bf16 -mtune=cortex-x4` on `iq12`/`f7` — without SVE, which Qualcomm disables in silicon — and `-march=armv8.2-a+fp16+dotprod+rcpc -mtune=cortex-a77` on `x60`), boosting CPU-side `vk_bench_verify` throughput on iQOO 12 at `903 MHz` by **+40.0% Gfx** (`7366 → 10314 pass/s`) and **+20.2% Compute** (`648 → 779 GFLOPS`). All targets share:
- **KGSL Large-Submit IB Chunking (`tu_knl_kgsl.cc`)**: Automatically chunks `IOCTL_KGSL_GPU_COMMAND` batches exceeding `1024` IBs into sequential in-order submissions on the same KGSL context, preventing kernel `KGSL_MAX_NUMIBS` (`2000` / `0x7d0`) `-EINVAL` → `VK_ERROR_DEVICE_LOST` failures (fixing Geekbench 7 **Fluid Simulation** `0` → **`8328`**, lifting total Vulkan score from **`1970`** → **`4251` (+115.8%)** on iQOO 12).
- **Lazy KGSL Power Constraint (`tu_queue.h`, `tu_knl_kgsl.cc`)**: Sets `KGSL_CONTEXT_PWR_CONSTRAINT` at context creation but commits `KGSL_PROP_PWR_CONSTRAINT` (`PWR_MAX`) lazily on the first non-empty GPU submit so probe/shader-compile contexts never pre-heat the SoC.
- **Compact LRU-Evicted On-Disk Shader Database (`disk_cache.c`, `disk_cache_os.c`, `mesa_cache_db_multipart.c`)**: Automatically enables Mesa's 8-part `DISK_CACHE_DATABASE` (`mesa_shader_cache_db/part0..part7`) in `/data/user/<user_id>/<pkg>/cache/` for normal app UIDs (`>= 10000`), replacing 256-bucket multi-file churn and cutting 3DMark warm init from **`21.64 s` → `17.38 s` (-20%)**.
- **Zero `vendor.mesa.*` SELinux Property Spam (`os_misc.c`)**: Skips SELinux-denied `vendor.*` sysprop lookups for untrusted Android app UIDs (`>= 10000`), cutting per-shader-compile Bionic denials to **0**.
- **SELinux-Safe Per-App Tuning (`kaos_tuning.c`)**: Resolves `/proc/self/cmdline` package name and loads overrides in priority order:
  1. Env vars (`TU_KGSL_PWR_HINT`, `KAOS_FORCE_CB`, `KAOS_ICACHE_MISS`, `KAOS_DISK_CACHE`, `KAOS_CACHED_COHERENT`, `KAOS_RESTRICT_SG64`, `KAOS_DEVICE_LOCAL_ONLY`, `KAOS_NO_CONS_LRZ`, `KAOS_NO_CONS_FDM`, `KAOS_AUTOTUNE`, `MESA_SHADER_CACHE_DISABLE`)
  2. `<carrier_lib_dir>/kaosgfx_tuning.conf` via `dladdr()` (Root Mode — zero SELinux denials; managed per-app by KaosGFX)
  3. `/sdcard/Android/data/<pkg>/files/kaosgfx/kaosgfx_tuning.conf` & `kaosgfx_driver_config.json` (Shizuku/Patch Mode)
  4. Built-in profiles (`com.primatelabs.parkdale`: `pwr_hint=1, disk_cache=1`; `com.futuremark.dmandroid.application`: `force_cb=1, icache_miss=1, disk_cache=1`)

---

## Monorepo Layout

```text
kaos-customgpu/
├── build_all.sh                     # Build all targets (or selected targets) into dist/
├── README.md                        # Monorepo overview & unified benchmark matrix
├── AILog.md                         # Consolidation & cross-device summary log
├── CREDITS.md                       # Upstream Turnip / AdrenoTools credits
├── LICENSE                          # Upstream GPLv3 license
├── iq12/
│   ├── build.sh                     # iQOO 12 (Adreno 750 / SDK 36) NDK r29 build script
│   ├── README.md
│   ├── AILog.md
│   └── patches/                     # QTI Gralloc 4 backend & SM8650 0x8e0x BR-only fix
├── f7/
│   ├── build.sh                     # Poco F7 (Adreno 825 / SDK 36) NDK r29 build script
│   ├── README.md
│   ├── AILog.md
│   └── patches/                     # QtiMapper5 SP-HAL, YUV/NV21 & NDK r29
├── x60/
│   ├── build.sh                     # Vivo X60 (Adreno 650 / SDK 34) NDK r29 build script
│   ├── README.md
│   ├── AILog.md
│   └── patches/                     # SM8250 QTI Gralloc 4 (23-int + NV21) & A6xx UBWC
├── patches/                         # Shared upstream patches (a6xx/a7xx/a8xx/android/common) + kaos/apply_kaos_perf.py
└── tools/
    ├── msm_kgsl.h                   # KGSL IOCTL definitions
    ├── kgsl_ahb_probe.c             # Live /dev/kgsl-3d0 & AHardwareBuffer layout probe
    └── vk_bench_verify.c            # Cross-device AHB/UBWC/NV12 verifier + Gfx/Compute benchmark
```

---

## Credits & License
- Upstream Turnip / Freedreno (`MIT`) and base Android build framework [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (see [`CREDITS.md`](CREDITS.md) and [`LICENSE`](LICENSE)).
- Per-device calibration & maintenance: **Kaos**.
