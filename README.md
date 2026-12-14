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
| **iQOO 12** (`A750`) | **`kaos-customgpu-iq12` (`TU_KGSL_PWR_HINT=1`)** | **YES** | **PASS / PASS / PASS** | **`7366.1/s` (`903 MHz`)** | **`648.29` (`903 MHz`)** | **`0`** |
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

Set `TU_KGSL_PWR_HINT=1` in the driver environment for max-power clock pinning (`KGSL_CONTEXT_PWR_CONSTRAINT` + `KGSL_CONSTRAINT_PWR_MAX`).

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
│   └── patches/                     # QtiMapper5 SP-HAL, YUV/NV21, TU_KGSL_PWR_HINT & NDK r29
├── x60/
│   ├── build.sh                     # Vivo X60 (Adreno 650 / SDK 34) NDK r29 build script
│   ├── README.md
│   ├── AILog.md
│   └── patches/                     # SM8250 QTI Gralloc 4 (23-int + NV21) & A6xx UBWC
├── patches/                         # Shared upstream Adreno-Tools-Drivers patches (a6xx/a7xx/a8xx/android/common)
└── tools/
    ├── msm_kgsl.h                   # KGSL IOCTL definitions
    ├── kgsl_ahb_probe.c             # Live /dev/kgsl-3d0 & AHardwareBuffer layout probe
    └── vk_bench_verify.c            # Cross-device AHB/UBWC/NV12 verifier + Gfx/Compute benchmark
```

---

## Credits & License
- Upstream Turnip / Freedreno (`MIT`) and base Android build framework [`StevenMXZ/Adreno-Tools-Drivers`](https://github.com/StevenMXZ/Adreno-Tools-Drivers) (see [`CREDITS.md`](CREDITS.md) and [`LICENSE`](LICENSE)).
- Per-device calibration & maintenance: **Kaos**.
