#!/bin/sh
set -eu

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC="$SCRIPT_DIR/GA402XVPowerBar.m"
APP="$SCRIPT_DIR/GA402XV Power.app"
BIN="$APP/Contents/MacOS/GA402XVPowerBar"
PLIST="$APP/Contents/Info.plist"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS"

clang -fobjc-arc -O2 -Wall -Wextra -Werror \
    -mmacosx-version-min=14.0 \
    -I"$SCRIPT_DIR/../ga402xv-ec-ctrl/include" \
    -framework Cocoa -framework IOKit -framework CoreFoundation \
    "$SRC" -o "$BIN"

cat >"$PLIST" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>zh_CN</string>
    <key>CFBundleDisplayName</key>
    <string>GA402XV Power</string>
    <key>CFBundleExecutable</key>
    <string>GA402XVPowerBar</string>
    <key>CFBundleIdentifier</key>
    <string>local.ga402xv.powerbar</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>GA402XV Power</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>1.0.0</string>
    <key>CFBundleVersion</key>
    <string>1.0.0</string>
    <key>LSMinimumSystemVersion</key>
    <string>14.0</string>
    <key>LSUIElement</key>
    <true/>
    <key>NSHighResolutionCapable</key>
    <true/>
</dict>
</plist>
EOF

plutil -lint "$PLIST"
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
echo "Built and signed: $APP"
