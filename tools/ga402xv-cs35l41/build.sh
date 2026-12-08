#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "$0")" && pwd)"
SDK="/Library/Developer/CommandLineTools/SDKs/MacOSX15.5.sdk"
KINC="$SDK/System/Library/Frameworks/Kernel.framework/Headers"
KEXT="$DIR/GA402XVCS35L41.kext"

cd "$DIR"
python3 EmbedFirmware.py

rm -rf "$KEXT" build_obj
mkdir -p "$KEXT/Contents/MacOS" build_obj
cp "$DIR/Info.plist" "$KEXT/Contents/Info.plist"

CFLAGS=(
    -arch x86_64
    -mmacosx-version-min=15.5
    -isysroot "$SDK"
    -mkernel
    -fapple-kext
    -fno-builtin
    -fno-common
    -O2
    -Wall -Wextra
    -DKERNEL -DKERNEL_PRIVATE -DAPPLE -DNeXT
    -I"$KINC"
    -I"$DIR"
)

CXXFLAGS=(
    "${CFLAGS[@]}"
    -fno-rtti
    -fno-exceptions
)

clang "${CFLAGS[@]}" -c "$DIR/GA402XVCS35L41_info.c" -o build_obj/GA402XVCS35L41_info.o
clang++ "${CXXFLAGS[@]}" -c "$DIR/GA402XVCS35L41.cpp" -o build_obj/GA402XVCS35L41.o
clang++ "${CXXFLAGS[@]}" -c "$DIR/GA402XVCS35L41UserClient.cpp" -o build_obj/GA402XVCS35L41UserClient.o

clang++ -arch x86_64 -mmacosx-version-min=15.5 -isysroot "$SDK" -mkernel -fapple-kext \
    -Xlinker -kext -nostdlib \
    build_obj/GA402XVCS35L41.o build_obj/GA402XVCS35L41UserClient.o build_obj/GA402XVCS35L41_info.o \
    -lkmod -lkmodc++ -lcc_kext \
    -o "$KEXT/Contents/MacOS/GA402XVCS35L41"

codesign -f -s - "$KEXT"

clang -arch x86_64 -O2 -Wall -Wextra \
    -framework IOKit -framework CoreFoundation \
    "$DIR/ga402xv-amp.c" -o "$DIR/ga402xv-amp"
codesign -f -s - "$DIR/ga402xv-amp"

echo "=== Undefined symbols in kext ==="
nm -u "$KEXT/Contents/MacOS/GA402XVCS35L41" | sort -u
echo "=== kextutil offline check ==="
kextutil -tn "$KEXT" || true
