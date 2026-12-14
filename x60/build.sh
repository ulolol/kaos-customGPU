#!/usr/bin/env bash
set -euo pipefail

DEVICE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$DEVICE_DIR/.." && pwd)"
WORKDIR="$REPO_ROOT/turnip_workdir"
MESA_DIR="$WORKDIR/mesa"
BUILD_DIR="$MESA_DIR/build-android-aarch64"
INSTALL_DIR="$WORKDIR/install"
DIST_DIR="$REPO_ROOT/dist"

NDK_ROOT="${ANDROID_NDK_ROOT:-/opt/homebrew/share/android-commandlinetools/ndk/29.0.14206865}"
HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"

case "$HOST_OS" in
    Darwin)
        NATIVE_SYS="darwin"
        NDK_HOST_TAG="darwin-x86_64"
        ;;
    Linux)
        NATIVE_SYS="linux"
        NDK_HOST_TAG="linux-x86_64"
        ;;
    *)
        echo "Unsupported host OS: $HOST_OS" >&2
        exit 1
        ;;
esac

case "$HOST_ARCH" in
    arm64|aarch64) NATIVE_CPU_FAM="aarch64"; NATIVE_CPU="arm64" ;;
    x86_64|amd64)  NATIVE_CPU_FAM="x86_64";  NATIVE_CPU="x86_64" ;;
    *)             NATIVE_CPU_FAM="$HOST_ARCH"; NATIVE_CPU="$HOST_ARCH" ;;
esac

NDK_BIN="$NDK_ROOT/toolchains/llvm/prebuilt/$NDK_HOST_TAG/bin"
[ -x "$NDK_BIN/aarch64-linux-android34-clang" ] || {
    echo "NDK clang not found at $NDK_BIN/aarch64-linux-android34-clang" >&2
    exit 1
}

if [ -d "/opt/homebrew/opt/bison/bin" ]; then
    export PATH="/opt/homebrew/opt/bison/bin:$PATH"
fi
if [ -d "$REPO_ROOT/.venv/bin" ]; then
    export PATH="$REPO_ROOT/.venv/bin:$PATH"
fi

[ -d "$MESA_DIR/.git" ] || {
    echo "Mesa repo missing at $MESA_DIR" >&2
    exit 1
}

echo "=== Resetting Mesa tree ==="
git -C "$MESA_DIR" checkout -- .
git -C "$MESA_DIR" clean -fd

cd "$MESA_DIR"
MESA_SHA="$(git rev-parse HEAD)"
echo "=== Mesa HEAD: $MESA_SHA ==="

apply_patch() {
    local patch_file="$REPO_ROOT/patches/$1"
    echo "  Applying $1..."
    git apply --check "$patch_file"
    git apply "$patch_file"
}

echo "=== Applying kaos-customgpu-x60 (A650 / SM8250) patch stack ==="
python3 -B "$REPO_ROOT/patches/android/fix_gralloc_flushall.py"
python3 -B "$DEVICE_DIR/patches/add_qtigralloc4_backend.py"
python3 -B "$REPO_ROOT/patches/android/add_ubwc_swapchain_usage.py"

apply_patch a6xx/0001-tu-a6xx-disable-d32s8-lrz-fast-clear.patch
apply_patch a6xx/0002-kgsl-context-recovery.patch
apply_patch common/tu-vauzi-mutable-ubwc.patch

if git apply --check "$REPO_ROOT/patches/a7xx/0003-re-engine-a6xx-a7xx-gen1.patch" 2>/dev/null; then
    apply_patch a7xx/0003-re-engine-a6xx-a7xx-gen1.patch
fi

python3 -B "$DEVICE_DIR/patches/apply_x60_patches.py"
python3 -B "$REPO_ROOT/patches/kaos/apply_kaos_perf.py" --target x60
python3 -m py_compile src/freedreno/common/freedreno_devices.py

mkdir -p "$WORKDIR/bin"
ln -sf "$(command -v clang)" "$WORKDIR/bin/cc"
ln -sf "$(command -v clang++)" "$WORKDIR/bin/c++"

export PATH="$WORKDIR/bin:$NDK_BIN:$PATH"
export CFLAGS="-D__ANDROID__ -Wno-error -Wno-gnu-empty-initializer -Wno-deprecated-declarations -Wno-incompatible-pointer-types-discards-qualifiers -Wno-incompatible-pointer-types"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="-fuse-ld=lld"

cat > "$MESA_DIR/android-aarch64.txt" <<EOF
[binaries]
ar = '$NDK_BIN/llvm-ar'
c = ['$NDK_BIN/aarch64-linux-android34-clang']
cpp = ['$NDK_BIN/aarch64-linux-android34-clang++', '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '--start-no-unused-arguments', '-static-libstdc++', '--end-no-unused-arguments']
c_ld = '$NDK_BIN/ld.lld'
cpp_ld = '$NDK_BIN/ld.lld'
strip = '$NDK_BIN/llvm-strip'
pkg-config = ['env', 'PKG_CONFIG_LIBDIR=$NDK_BIN/pkg-config', '$(command -v pkg-config)']

[built-in options]
c_args = ['-O3', '-march=armv8.2-a+fp16+dotprod+rcpc', '-mtune=cortex-a77', '-D__ANDROID__', '-Wno-error', '-Wno-gnu-empty-initializer', '-Wno-deprecated-declarations', '-Wno-incompatible-pointer-types-discards-qualifiers', '-Wno-incompatible-pointer-types']
cpp_args = ['-O3', '-march=armv8.2-a+fp16+dotprod+rcpc', '-mtune=cortex-a77', '-D__ANDROID__', '-Wno-error', '-Wno-gnu-empty-initializer', '-Wno-deprecated-declarations', '-Wno-incompatible-pointer-types-discards-qualifiers', '-Wno-incompatible-pointer-types']
c_link_args = ['-fuse-ld=lld']
cpp_link_args = ['-fuse-ld=lld']

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8'
endian = 'little'
EOF

cat > "$MESA_DIR/native.txt" <<EOF
[build_machine]
system = '$NATIVE_SYS'
cpu_family = '$NATIVE_CPU_FAM'
cpu = '$NATIVE_CPU'
endian = 'little'
c = ['$(command -v clang)']
cpp = ['$(command -v clang++)']
ar = ['$(command -v ar)']
strip = ['$(command -v strip)']
EOF

rm -rf "$BUILD_DIR" "$INSTALL_DIR"
meson setup "$BUILD_DIR" \
    --cross-file "$MESA_DIR/android-aarch64.txt" \
    --native-file "$MESA_DIR/native.txt" \
    --prefix "$INSTALL_DIR" \
    --libdir lib \
    -Dbuildtype=release \
    -Db_ndebug=true \
    -Db_lto=true \
    -Db_lto_mode=thin \
    -Dallow-broken-lto=true \
    -Dstrip=true \
    -Dplatforms=android \
    -Dvideo-codecs= \
    -Dplatform-sdk-version=34 \
    -Dandroid-stub=true \
    -Dgallium-drivers= \
    -Dvulkan-drivers=freedreno \
    -Dvulkan-beta=true \
    -Dfreedreno-kmds=kgsl \
    -Degl=disabled \
    -Dandroid-libbacktrace=disabled

ninja -C "$BUILD_DIR" install

SO_PATH="$INSTALL_DIR/lib/libvulkan_freedreno.so"
[ -f "$SO_PATH" ] || { echo "FATAL: $SO_PATH not produced" >&2; exit 1; }

echo "=== Verifying ELF DT_NEEDED ==="
"$NDK_BIN/llvm-readelf" -d "$SO_PATH" | grep -E "NEEDED|SONAME"

HEADER_VER="$(awk '$2 == "VK_HEADER_VERSION" {print $3}' include/vulkan/vulkan_core.h)"
mkdir -p "$DIST_DIR"
STAGE_DIR="$WORKDIR/pkg"
rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR"
cp "$SO_PATH" "$STAGE_DIR/libvulkan_freedreno.so"

python3 - "$MESA_SHA" "$HEADER_VER" "$STAGE_DIR/meta.json" <<'PYMETA'
import json
import sys
from pathlib import Path

commit, header_version, output = sys.argv[1:]
meta = {
    "schemaVersion": 1,
    "name": "kaos-customgpu-x60",
    "description": f"Custom Mesa 27.0 Turnip fork calibrated for Vivo X60 (Adreno 650 / SM8250 / Android 14 / QTI Gralloc4 + UBWC). Mesa {commit[:10]}",
    "author": "Kaos",
    "packageVersion": "1.0.0",
    "vendor": "Mesa",
    "driverVersion": f"Vulkan 1.4.{header_version}",
    "minApi": 28,
    "libraryName": "libvulkan_freedreno.so",
}
Path(output).write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
PYMETA

ARCHIVE="$DIST_DIR/kaos-customgpu-x60.zip"
rm -f "$ARCHIVE"
(cd "$STAGE_DIR" && zip -9 -q "$ARCHIVE" libvulkan_freedreno.so meta.json)
unzip -tq "$ARCHIVE"
ls -lh "$ARCHIVE"
echo "=== Build complete: $ARCHIVE ==="
