#!/bin/bash
# install-priv.sh - install ga402xvctl + sudoers least-privilege rule. Idempotent.
# Usage: sudo ./install-priv.sh [--uninstall]
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
BIN_SRC="$HERE/build/ga402xvctl"
BIN_DST=/usr/local/libexec/ga402xvctl
SUD_SRC="$HERE/sudoers.d/ga402xvec"
SUD_DST=/etc/sudoers.d/ga402xvec
BK=/var/root/ga402xvec-backup
[ "$(uname -s)" = Darwin ] || { echo "macOS only" >&2; exit 1; }
[ "$(id -u)" -eq 0 ] || { echo "run with sudo" >&2; exit 1; }
mkdir -p "$BK"
ts=$(date +%Y%m%d-%H%M%S)

if [ "${1:-}" = "--uninstall" ]; then
    [ -f "$SUD_DST" ] && cp -p "$SUD_DST" "$BK/ga402xvec.sudoers.$ts" && rm -f "$SUD_DST"
    [ -f "$BIN_DST" ] && cp -p "$BIN_DST" "$BK/ga402xvctl.$ts" && rm -f "$BIN_DST"
    visudo -c >/dev/null && echo "uninstalled (backups in $BK)"
    exit 0
fi

[ -x "$BIN_SRC" ] || { echo "build first: ./build.sh <MacKernelSDK>" >&2; exit 1; }
visudo -cf "$SUD_SRC" || { echo "sudoers template invalid, aborting" >&2; exit 1; }

[ -f "$BIN_DST" ] && cp -p "$BIN_DST" "$BK/ga402xvctl.$ts"
[ -f "$SUD_DST" ] && cp -p "$SUD_DST" "$BK/ga402xvec.sudoers.$ts"

install -d -o root -g wheel -m 0755 /usr/local/libexec
install -o root -g wheel -m 0755 "$BIN_SRC" "$BIN_DST"

tmp=$(mktemp /etc/sudoers.d/.ga402xvec.XXXXXX)
cp "$SUD_SRC" "$tmp"; chown root:wheel "$tmp"; chmod 0440 "$tmp"
if visudo -cf "$tmp" >/dev/null; then mv -f "$tmp" "$SUD_DST"; else rm -f "$tmp"; echo "validation failed" >&2; exit 1; fi
visudo -c >/dev/null || { echo "global sudoers check failed, restoring" >&2; rm -f "$SUD_DST"; exit 1; }

echo "installed $BIN_DST and $SUD_DST"
echo "writes still require: sudo sysctl debug.ga402xvec_write=1"
