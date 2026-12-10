#!/bin/bash
# uninstall-autopower.sh - remove GA402XV auto power LaunchDaemon. Usage: sudo ./uninstall-autopower.sh [--purge]
set -euo pipefail
PLIST=/Library/LaunchDaemons/com.ga402xv.autopower.plist
[ "$(id -u)" -eq 0 ] || { echo "need root: sudo $0" >&2; exit 1; }
launchctl bootout system "$PLIST" 2>/dev/null || true
rm -f "$PLIST" /usr/local/libexec/ga402xv-auto-power-daemon.sh
[ "${1:-}" = --purge ] && rm -f /var/db/ga402xv-powersave/autopower.state
echo "removed. EC keeps last PPT/fan values until reboot; set manually with: sudo ga402xvctl ppt 45"
