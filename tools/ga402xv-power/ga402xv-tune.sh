#!/bin/sh
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin

CONF=/Library/NullMoth/ga402xv-profile.conf
LOG=/Library/NullMoth/ga402xv-tune.log
POWER=/Library/NullMoth/ga402xv-power

PROFILE=quiet
FLIP_LATCH=2
if [ -f "$CONF" ]; then
    . "$CONF"
fi

log() {
    printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$1" >> "$LOG"
}

: > "$LOG"
log "ga402xv-tune starting (PROFILE=$PROFILE FLIP_LATCH=$FLIP_LATCH)"

# Wait up to 60s for NVRMFB.kext to load and expose debug.nvrmfb_flip_latch
i=0
while [ "$i" -lt 60 ]; do
    if sysctl -n debug.nvrmfb_flip_latch >/dev/null 2>&1; then
        if sysctl -w "debug.nvrmfb_flip_latch=$FLIP_LATCH" >/dev/null 2>&1; then
            log "set debug.nvrmfb_flip_latch=$FLIP_LATCH"
        else
            log "failed setting debug.nvrmfb_flip_latch=$FLIP_LATCH"
        fi
        break
    fi
    i=$((i + 1))
    sleep 1
done
if [ "$i" -ge 60 ]; then
    log "timed out waiting for debug.nvrmfb_flip_latch"
fi

# Wait up to 30s for AMDRyzenCPUPowerManagement service to be ready
j=0
while [ "$j" -lt 30 ]; do
    if [ -x "$POWER" ] && "$POWER" status >/dev/null 2>&1; then
        if "$POWER" "$PROFILE" >/dev/null 2>&1; then
            log "applied CPU profile=$PROFILE"
        else
            log "failed applying CPU profile=$PROFILE"
        fi
        break
    fi
    j=$((j + 1))
    sleep 1
done
if [ "$j" -ge 30 ]; then
    log "timed out waiting for AMDRyzenCPUPowerManagement"
fi

exit 0
