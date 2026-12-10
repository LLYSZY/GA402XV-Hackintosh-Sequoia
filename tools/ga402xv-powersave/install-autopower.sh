#!/bin/bash
# install-autopower.sh - install GA402XV auto power LaunchDaemon. Usage: sudo ./install-autopower.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN=/usr/local/libexec/ga402xv-auto-power-daemon.sh
PLIST=/Library/LaunchDaemons/com.ga402xv.autopower.plist
[ "$(id -u)" -eq 0 ] || { echo "need root: sudo $0" >&2; exit 1; }
[ -x /usr/local/libexec/ga402xvctl ] || { echo "ga402xvctl not installed (run ga402xv-ec-ctrl/install-priv.sh first)" >&2; exit 1; }
bash -n "$HERE/auto-power-daemon.sh"
plutil -lint "$HERE/com.ga402xv.autopower.plist"
mkdir -p /usr/local/libexec /var/db/ga402xv-powersave
install -o root -g wheel -m 0755 "$HERE/auto-power-daemon.sh" "$BIN"
install -o root -g wheel -m 0644 "$HERE/com.ga402xv.autopower.plist" "$PLIST"
launchctl bootout system "$PLIST" 2>/dev/null || true
launchctl bootstrap system "$PLIST"
echo "installed. log: /var/log/ga402xv-autopower.log ; state: $BIN status"
[ "$(sysctl -n debug.ga402xvec_write 2>/dev/null)" = 1 ] || echo "note: debug.ga402xvec_write is not 1 -> daemon will run degraded (no EC writes)"
