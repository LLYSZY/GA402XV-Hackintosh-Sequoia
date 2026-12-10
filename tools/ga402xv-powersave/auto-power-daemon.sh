#!/bin/bash
# auto-power-daemon.sh - GA402XV AC/Battery auto power + fan profile daemon (macOS).
# Usage: auto-power-daemon.sh [run|once|status]
#   run    : poll loop (LaunchDaemon, root)
#   once   : process one sample and exit (tests; GA_SAMPLE="AC 80" / "BAT 42" / "UNK -1")
#   status : print saved state
# Writes ONLY through ga402xvctl (which re-validates every value against ga402xvec_abi.h).
# Note: ABI has no thermal-policy ID; "quiet"/"balanced" here = PPT + fan curve only.
set -uo pipefail

CTL="${GA_CTL:-/usr/local/libexec/ga402xvctl}"
PMSET="${GA_PMSET:-/usr/bin/pmset}"
STATE_DIR="${GA_STATE_DIR:-/var/db/ga402xv-powersave}"
STATE_FILE="$STATE_DIR/autopower.state"
POLL_S="${GA_POLL_S:-5}"
DEBOUNCE_N="${GA_DEBOUNCE_N:-2}"   # same desired profile N samples in a row
BACKOFF_MAX=300
DEGRADED_AFTER=3

LOWBAT_PCT=20        # enter lowbat at <= 20 %
LOWBAT_HYST=5        # leave lowbat at >= 25 %
PPT_MIN=15; PPT_MAX=65   # mirror GA_PPT_MIN_W / GA_PPT_MAX_W
PPT_AC=45
PPT_BAT=18
PPT_LOW=15
# 8 temps (strictly increasing, <=100) / 8 duty (non-decreasing, <=100, >=98C -> 100, last >=60)
FAN_BAL_T="40 50 60 70 78 86 93 98"
FAN_BAL_P="10 18 28 40 55 70 85 100"
FAN_QUIET_T="45 55 65 72 80 88 94 98"
FAN_QUIET_P="0 0 15 25 40 60 80 100"

APPLIED=""; PENDING=""; COUNT=0; FAILS=0; NEXT_TRY=0

log() { printf '%s ga402xv-autopower: %s\n' "$(date '+%Y-%m-%dT%H:%M:%S')" "$*"; }
now_s() { if [ -n "${GA_NOW:-}" ]; then echo "$GA_NOW"; else date +%s; fi; }
is_int() { case "$1" in ''|*[!0-9]*) return 1;; *) return 0;; esac; }

load_state() {
    [ -f "$STATE_FILE" ] || return 0
    local k v
    while IFS='=' read -r k v; do
        case "$k" in
            applied) case "$v" in balanced|quiet|lowbat) APPLIED=$v;; esac;;
            pending) case "$v" in balanced|quiet|lowbat) PENDING=$v;; esac;;
            count)   is_int "$v" && COUNT=$v;;
            fails)   is_int "$v" && FAILS=$v;;
            next_try) is_int "$v" && NEXT_TRY=$v;;
        esac
    done < "$STATE_FILE"
}

save_state() {
    mkdir -p "$STATE_DIR" || return 1
    local tmp="$STATE_FILE.tmp.$$"
    printf 'applied=%s\npending=%s\ncount=%s\nfails=%s\nnext_try=%s\n' \
        "$APPLIED" "$PENDING" "$COUNT" "$FAILS" "$NEXT_TRY" > "$tmp" && mv -f "$tmp" "$STATE_FILE"
}

# -> "AC 87" | "BAT 54" | "UNK -1"
read_power() {
    if [ -n "${GA_SAMPLE:-}" ]; then echo "$GA_SAMPLE"; return; fi
    local out src pct
    out="$("$PMSET" -g batt 2>/dev/null)" || { echo "UNK -1"; return; }
    case "$out" in
        *"'AC Power'"*) src=AC;;
        *"'Battery Power'"*) src=BAT;;
        *) src=UNK;;
    esac
    pct="$(printf '%s\n' "$out" | sed -n 's/.*[^0-9]\([0-9]\{1,3\}\)%.*/\1/p' | head -n 1)"
    is_int "$pct" || pct=-1
    echo "$src $pct"
}

# desired src pct current -> profile (empty = no opinion)
desired() {
    local src=$1 pct=$2 cur=$3
    case "$src" in
        AC) echo balanced;;
        BAT)
            if is_int "$pct" && [ "$pct" -le "$LOWBAT_PCT" ]; then echo lowbat
            elif [ "$cur" = lowbat ] && is_int "$pct" && [ "$pct" -lt $((LOWBAT_PCT + LOWBAT_HYST)) ]; then echo lowbat
            else echo quiet; fi;;
        *) echo "$cur";;   # unknown source: keep whatever is applied
    esac
}

# curve_ok "t1..t8" "p1..p8"  (bash port of ga402xvec_curve_ok)
curve_ok() {
    local -a t p
    read -r -a t <<< "$1"; read -r -a p <<< "$2"
    [ "${#t[@]}" -eq 8 ] && [ "${#p[@]}" -eq 8 ] || return 1
    local i
    for i in 0 1 2 3 4 5 6 7; do
        is_int "${t[$i]}" && is_int "${p[$i]}" || return 1
        [ "${t[$i]}" -le 100 ] && [ "${p[$i]}" -le 100 ] || return 1
        if [ "$i" -gt 0 ]; then
            [ "${t[$i]}" -gt "${t[$((i-1))]}" ] || return 1
            [ "${p[$i]}" -ge "${p[$((i-1))]}" ] || return 1
        fi
        if [ "${t[$i]}" -ge 98 ] && [ "${p[$i]}" -lt 100 ]; then return 1; fi
    done
    [ "${p[7]}" -ge 60 ]
}

# 0 ok, 1 io error, 2 config rejected
apply_profile() {
    local prof=$1 ppt ft fp rc fanfail=0 which
    case "$prof" in
        balanced) ppt=$PPT_AC;  ft=$FAN_BAL_T;   fp=$FAN_BAL_P;;
        quiet)    ppt=$PPT_BAT; ft=$FAN_QUIET_T; fp=$FAN_QUIET_P;;
        lowbat)   ppt=$PPT_LOW; ft=$FAN_QUIET_T; fp=$FAN_QUIET_P;;
        *) log "unknown profile $prof"; return 2;;
    esac
    if [ "$ppt" -lt "$PPT_MIN" ] || [ "$ppt" -gt "$PPT_MAX" ]; then log "ppt $ppt outside $PPT_MIN..$PPT_MAX"; return 2; fi
    curve_ok "$ft" "$fp" || { log "fan curve for $prof rejected locally"; return 2; }
    [ -x "$CTL" ] || { log "ctl missing: $CTL"; return 1; }

    "$CTL" ppt "$ppt"; rc=$?
    case $rc in
        0) ;;
        3) log "ppt $ppt: A3 failed, rolled back"; return 1;;
        4) log "ppt $ppt: A0/A3 INCONSISTENT, retrying once"
           "$CTL" ppt "$ppt" || { log "ppt retry failed"; return 1; };;
        *) log "ppt $ppt failed rc=$rc"; return 1;;
    esac
    for which in cpu gpu; do
        # shellcheck disable=SC2086  # intentional word split into 16 args
        "$CTL" fan "$which" $ft $fp || { log "fan $which curve failed (firmware curve stays)"; fanfail=1; }
    done
    [ "$fanfail" -eq 0 ] || [ "${GA_FAN_OPTIONAL:-0}" = "1" ] || return 1
    return 0
}

step() {
    local src pct want now b
    read -r src pct <<< "$(read_power)"
    want="$(desired "$src" "$pct" "$APPLIED")"
    [ -n "$want" ] || return 0
    if [ "$want" = "$PENDING" ]; then COUNT=$((COUNT + 1)); else PENDING=$want; COUNT=1; fi
    [ "$COUNT" -ge "$DEBOUNCE_N" ] || return 0          # debounce
    [ "$COUNT" -le 1000 ] || COUNT=1000
    if [ "$want" = "$APPLIED" ]; then FAILS=0; NEXT_TRY=0; return 0; fi   # dedup
    now="$(now_s)"
    [ "$now" -ge "$NEXT_TRY" ] || return 0               # backoff
    if apply_profile "$want"; then
        log "applied $want ($src ${pct}%)"
        APPLIED=$want; FAILS=0; NEXT_TRY=0
    else
        FAILS=$((FAILS + 1)); [ "$FAILS" -le 6 ] || FAILS=6
        b=$((POLL_S << FAILS)); [ "$b" -le "$BACKOFF_MAX" ] || b=$BACKOFF_MAX
        NEXT_TRY=$((now + b))
        if [ "$FAILS" -ge "$DEGRADED_AFTER" ]; then log "DEGRADED: $FAILS failures, retry in ${b}s"; else log "apply $want failed, retry in ${b}s"; fi
    fi
}

case "${1:-run}" in
    run)
        log "start poll=${POLL_S}s debounce=$DEBOUNCE_N ctl=$CTL"
        if command -v sysctl >/dev/null 2>&1 && [ "$(sysctl -n debug.ga402xvec_write 2>/dev/null)" != 1 ]; then
            log "warning: debug.ga402xvec_write != 1, EC writes will fail (degraded mode)"
        fi
        load_state
        trap 'save_state; log stop; exit 0' TERM INT
        while :; do step; save_state; sleep "$POLL_S" & wait $!; done;;
    once) load_state; step; save_state;;
    status) load_state; printf 'applied=%s pending=%s count=%s fails=%s next_try=%s\n' "$APPLIED" "$PENDING" "$COUNT" "$FAILS" "$NEXT_TRY";;
    *) echo "usage: $0 [run|once|status]" >&2; exit 2;;
esac
