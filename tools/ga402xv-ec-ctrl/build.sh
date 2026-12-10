#!/bin/bash
# build.sh - build GA402XVEC.kext + ga402xvctl on macOS 15.x. Never installs/loads.
# Usage: ./build.sh <MacKernelSDK>
set -euo pipefail
MKSDK=${1:?usage: build.sh <MacKernelSDK>}
HERE=$(cd "$(dirname "$0")" && pwd)
B="$HERE/build"; K="$B/GA402XVEC.kext"
[ "$(uname -s)" = Darwin ] || { echo "macOS only" >&2; exit 1; }
mkdir -p "$K/Contents/MacOS"
CF="-arch x86_64 -mmacosx-version-min=11.0 -mkernel -fno-builtin -fno-common -nostdinc -I$MKSDK/Headers -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -Os -Wall"
clang -x c $CF -c "$HERE/kext/kmod_info.c" -o "$B/kmod_info.o"
clang++ $CF -std=c++17 -fapple-kext -fno-rtti -fno-exceptions -c "$HERE/kext/GA402XVEC.cpp" -o "$B/GA402XVEC.o"
clang++ -arch x86_64 -mmacosx-version-min=11.0 -nostdlib -Xlinker -kext -L"$MKSDK/Library/x86_64" -lkmodc++ -lkmod -lcc_kext \
  "$B/kmod_info.o" "$B/GA402XVEC.o" -o "$K/Contents/MacOS/GA402XVEC"
cp "$HERE/kext/Info.plist" "$K/Contents/Info.plist"
codesign --force --sign - "$K"
xcrun clang -arch x86_64 -O2 -Wall -o "$B/ga402xvctl" "$HERE/cli/ga402xvctl.c" -framework IOKit -framework CoreFoundation
plutil -lint "$K/Contents/Info.plist"
kmutil libraries -p "$K" --undef-symbols || { echo "kmutil: unresolved symbols" >&2; exit 1; }
echo "built $K and $B/ga402xvctl (not installed)"
