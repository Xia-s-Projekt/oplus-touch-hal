#!/usr/bin/env bash
# Builds the Oplus touch HAL for aarch64 (vendor executable).
#
#   ./build.sh            build into build/out/
#
# The AIDL backend is regenerated from aidl/ every run and the reserved
# transaction codes are rewritten to the pair the ROM's client stub uses
# (see tools/fix_reserved_codes.py).
set -euo pipefail

TREE="$(cd "$(dirname "$0")" && pwd)"
NDK="${NDK:-${ANDROID_NDK_HOME:-/opt/android-ndk}}"
BUILD_TOOLS="${BUILD_TOOLS:-/opt/android-sdk/build-tools/35.0.0}"
ROM="${ROM:-$TREE/../vendor-tree}"

PREBUILT=$NDK/toolchains/llvm/prebuilt/linux-x86_64
SYSROOT=$PREBUILT/sysroot
CC=$PREBUILT/bin/aarch64-linux-android34-clang++

SRC=$TREE/build/aidl_src
GEN=$TREE/build/aidl_gen
OUT=$TREE/build/out
BUILTINS=$PREBUILT/lib/clang/18/lib/linux/libclang_rt.builtins-aarch64-android.a

# 1. prepare the AIDL sources. The declaration in aidl/ carries @VintfStability,
#    which forces --structured and makes the generated binder VINTF-stable; a
#    VINTF-stable binder is refused by servicemanager unless the instance is
#    declared in the device VINTF manifest. The generation therefore drops the
#    annotation so the service can register under any instance name.
rm -rf "$SRC" "$GEN"
mkdir -p "$GEN"
cp -r "$TREE/aidl" "$SRC"
find "$SRC" -name '*.aidl' -exec sed -i '/@VintfStability/d' {} +

# 2. generate the AIDL backend
( cd "$SRC" && "$BUILD_TOOLS/aidl" --lang=ndk \
    --hash=ef41c5fab372bb5ad6a417f606845c87cf0e9b17 --version 2 \
    --out="$GEN" --header_out="$GEN" -I. \
    vendor/oplus/hardware/touch/IOplusTouch.aidl \
    vendor/oplus/hardware/touch/IOplusTouchEventCallback.aidl \
    vendor/oplus/hardware/touch/OplusTouchInfo.aidl )

# 2. rewrite the reserved transaction codes to the client's pair
python3 "$TREE/tools/fix_reserved_codes.py" "$GEN"

# 3. compile
mkdir -p "$OUT"
$CC -std=c++17 -O2 -fPIE -fvisibility=hidden \
-Wall -Wno-unused-parameter \
-I"$TREE/include" -I"$GEN" \
-c "$TREE/src/OplusTouchService.cpp" -o "$OUT/OplusTouchService.o"
for src in "$TREE"/src/GestureShape.cpp "$TREE"/src/GestureWatcher.cpp "$TREE"/src/CameraLauncher.cpp "$TREE"/src/TouchNodeBackend.cpp; do
$CC -std=c++17 -O2 -fPIE -fvisibility=hidden \
    -Wall -Wno-unused-parameter \
    -I"$TREE/include" -I"$GEN" -I"$TREE/src" \
    -c "$src" -o "$OUT/$(basename "${src%.cpp}").o"
done
for src in "$GEN"/vendor/oplus/hardware/touch/*.cpp; do
    $CC -std=c++17 -O2 -fPIE -fvisibility=hidden \
        -I"$TREE/include" -I"$GEN" \
        -c "$src" -o "$OUT/$(basename "${src%.cpp}").o"
done
$CC -std=c++17 -O2 -fPIE -fvisibility=hidden \
    -Wall -Wno-unused-parameter \
    -I"$TREE/include" -I"$GEN" \
    -c "$TREE/src/TouchClient.cpp" -o "$OUT/TouchClient.o"

# 4. link: static libc++, the device's libbinder_ndk for the platform entry points
( cd "$OUT" && "$PREBUILT/bin/llvm-ar" x "$BUILTINS" emutls.c.o )
$CC -pie -fPIE \
    "$OUT/OplusTouchService.o" \
    "$OUT/GestureShape.o" "$OUT/GestureWatcher.o" "$OUT/CameraLauncher.o" \
    "$OUT/TouchNodeBackend.o" \
    "$OUT/IOplusTouch.o" "$OUT/IOplusTouchEventCallback.o" "$OUT/OplusTouchInfo.o" \
    "$OUT/emutls.c.o" \
    -L"$ROM/system/system/lib64" -lbinder_ndk -llog \
    -Wl,--whole-archive \
        "$SYSROOT/usr/lib/aarch64-linux-android/libc++_static.a" \
        "$SYSROOT/usr/lib/aarch64-linux-android/libc++abi.a" \
    -Wl,--no-whole-archive \
    -lm -ldl \
    -o "$OUT/vendor.oplus.hardware.touch-V2-service"

# 6. the verification client
$CC -pie -fPIE \
    "$OUT/TouchClient.o" \
    "$OUT/IOplusTouch.o" "$OUT/IOplusTouchEventCallback.o" "$OUT/OplusTouchInfo.o" \
    "$OUT/emutls.c.o" \
    -L"$ROM/system/system/lib64" -lbinder_ndk -llog \
    -Wl,--whole-archive \
        "$SYSROOT/usr/lib/aarch64-linux-android/libc++_static.a" \
        "$SYSROOT/usr/lib/aarch64-linux-android/libc++abi.a" \
    -Wl,--no-whole-archive \
    -lm -ldl \
    -o "$OUT/touch-client"

echo "built: $OUT/vendor.oplus.hardware.touch-V2-service"
"$PREBUILT/bin/llvm-readelf" -d "$OUT/vendor.oplus.hardware.touch-V2-service" | grep NEEDED || true
