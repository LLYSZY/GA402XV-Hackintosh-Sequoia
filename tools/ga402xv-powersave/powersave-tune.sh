#!/bin/bash
# powersave-tune.sh - GA402XV battery (off-AC) power tuning for macOS. Idempotent.
# Usage: sudo ./powersave-tune.sh [apply|status|restore]
# Only touches pmset battery profile (-b). Backs up current settings first.
set -euo pipefail

BK_DIR="/var/db/ga402xv-powersave"
BK_FILE="$BK_DIR/pmset-custom.bak"
ACTION="${1:-apply}"

need_root() {
    if [ "$(id -u)" -ne 0 ]; then
        echo "need root: sudo $0 $ACTION" >&2
        exit 1
    fi
}

backup() {
    mkdir -p "$BK_DIR"
    if [ ! -f "$BK_FILE" ]; then
        pmset -g custom > "$BK_FILE"
        echo "backup -> $BK_FILE"
    else
        echo "backup exists, keep: $BK_FILE"
    fi
}

set_b() {
    # set_b key value : battery profile only
    pmset -b "$1" "$2" && echo "  -b $1=$2"
}

apply() {
    need_root
    backup
    echo "applying battery profile..."
    set_b displaysleep 3
    set_b disksleep 10
    set_b sleep 15
    set_b powernap 0
    set_b tcpkeepalive 0
    set_b womp 0
    set_b ttyskeepawake 0
    set_b proximitywake 0
    set_b lowpowermode 1 2>/dev/null || echo "  lowpowermode unsupported, skip"
    # S0ix only (no _S3): keep hibernatemode 0, standby off to avoid deep-sleep resume issues
    set_b hibernatemode 0
    set_b standby 0
    echo "done. current:"
    pmset -g custom
}

status() {
    pmset -g custom
    echo "--- assertions ---"
    pmset -g assertions | sed -n '1,40p'
    echo "--- last wake reasons ---"
    pmset -g log | grep -E 'Wake from|DarkWake|Wake reason' | tail -n 15 || true
}

restore() {
    need_root
    if [ ! -f "$BK_FILE" ]; then
        echo "no backup at $BK_FILE" >&2
        exit 1
    fi
    echo "restoring battery profile from $BK_FILE"
    awk '/^Battery Power:/{f=1;next} /^[A-Z].*:$/{f=0} f&&NF==2{print $1,$2}' "$BK_FILE" |
    while read -r k v; do
        pmset -b "$k" "$v" 2>/dev/null && echo "  -b $k=$v" || echo "  skip $k"
    done
}

case "$ACTION" in
    apply) apply ;;
    status) status ;;
    restore) restore ;;
    *) echo "usage: $0 [apply|status|restore]" >&2; exit 2 ;;
esac
