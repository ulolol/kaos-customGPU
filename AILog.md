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
5. **Compiler & Extension Differences (`ir3` vs `libllvm-qgl` / `VK_KHR_cooperative_matrix`)**: Mesa `ir3` differs in register pressure, shared-memory scheduling, and LPAC/wave tuning compared to Qualcomm's proprietary `libllvm-qgl`/`libllvm-glnext` compiler (visible in `Particle Physics` `0.33×` and `Horizon/Photo/Video/RAW` `~0.80×`), and Geekbench checks `VK_KHR_cooperative_matrix` / feature gates where `Fluid Simulation` skipped (`units=0`).

