#!/usr/bin/env python3
"""Offline simulation tests for auto-power-daemon.sh.
A) pure-Python model of the daemon state machine (constants parsed from the script)
B) same scenarios against the real script in `once` mode with a fake ga402xvctl, if bash is available
"""
import os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "auto-power-daemon.sh")
SRC = open(SCRIPT, "rb").read().decode()
TOTAL = FAILS = 0

def check(cond, msg):
    global TOTAL, FAILS
    TOTAL += 1
    if not cond:
        FAILS += 1
        print("FAIL:", msg)

def const(name):
    m = re.search(r'^\s*(?:[A-Z_]+=\S+;\s*)*' + name + r'="?([^"\n;]*)"?', SRC, re.M)
    assert m, name
    return m.group(1).split("#", 1)[0].strip()

C = {k: const(k) for k in ["PPT_AC", "PPT_BAT", "PPT_LOW", "PPT_MIN", "PPT_MAX", "LOWBAT_PCT", "LOWBAT_HYST",
                           "FAN_BAL_T", "FAN_BAL_P", "FAN_QUIET_T", "FAN_QUIET_P", "BACKOFF_MAX"]}
POLL, DEB = 5, 2

def curve_ok(t, p):  # port of ga402xvec_curve_ok (ga402xvec_abi.h)
    if len(t) != 8 or len(p) != 8: return False
    for i in range(8):
        if t[i] > 100 or p[i] > 100: return False
        if i and (t[i] <= t[i-1] or p[i] < p[i-1]): return False
        if t[i] >= 98 and p[i] < 100: return False
    return p[7] >= 60

ints = lambda s: [int(x) for x in s.split()]
PROF = {"balanced": (int(C["PPT_AC"]), C["FAN_BAL_T"], C["FAN_BAL_P"]),
        "quiet": (int(C["PPT_BAT"]), C["FAN_QUIET_T"], C["FAN_QUIET_P"]),
        "lowbat": (int(C["PPT_LOW"]), C["FAN_QUIET_T"], C["FAN_QUIET_P"])}

def calls(prof):
    ppt, t, p = PROF[prof]
    return [f"ppt {ppt}", f"fan cpu {t} {p}", f"fan gpu {t} {p}"]

# ---------- A) model ----------
class Model:
    name = "model"
    def __init__(self):
        self.applied = self.pending = ""; self.count = self.fails = self.next_try = 0; self.now = 1000
    def desired(self, src, pct):
        lo, hy = int(C["LOWBAT_PCT"]), int(C["LOWBAT_HYST"])
        if src == "AC": return "balanced"
        if src == "BAT":
            if 0 <= pct <= lo: return "lowbat"
            if self.applied == "lowbat" and 0 <= pct < lo + hy: return "lowbat"
            return "quiet"
        return self.applied
    def step(self, sample, fail_ppt=False, fail_fan=False):
        self.now += POLL; out = []
        src, pct = sample.split(); want = self.desired(src, int(pct))
        if not want: return out
        if want == self.pending: self.count += 1
        else: self.pending, self.count = want, 1
        if self.count < DEB: return out
        if want == self.applied: self.fails = self.next_try = 0; return out
        if self.now < self.next_try: return out
        c = calls(want); out.append(c[0]); ok = not fail_ppt
        if ok:
            out += c[1:]; ok = not fail_fan
        if ok: self.applied, self.fails, self.next_try = want, 0, 0
        else:
            self.fails = min(self.fails + 1, 6)
            self.next_try = self.now + min(POLL << self.fails, int(C["BACKOFF_MAX"]))
        return out

# ---------- B) real script ----------
FAKE_CTL = """#!/bin/bash
echo "$*" >> "$FAKE_LOG"
case "$1" in
  ppt) [ -n "${FAKE_FAIL_PPT:-}" ] && exit 1;;
  fan) [ -n "${FAKE_FAIL_FAN:-}" ] && exit 1;;
esac
exit 0
"""
def find_bash():
    for c in [os.environ.get("GA_BASH"), r"C:\Program Files\Git\bin\bash.exe", shutil.which("bash")]:
        if c and os.path.exists(c) and "System32" not in c: return c
    return None
fs = lambda p: p.replace("\\", "/")

class Bash:
    name = "bash"
    def __init__(self, bash):
        self.bash = bash; self.d = tempfile.mkdtemp(prefix="gaap_"); self.now = 1000
        self.ctl = os.path.join(self.d, "ga402xvctl"); self.log = os.path.join(self.d, "ctl.log")
        with open(self.ctl, "w", newline="\n") as f: f.write(FAKE_CTL)
        os.chmod(self.ctl, 0o755); open(self.log, "w").close()
    def step(self, sample, fail_ppt=False, fail_fan=False):
        self.now += POLL
        env = dict(os.environ, GA_SAMPLE=sample, GA_NOW=str(self.now), GA_CTL=fs(self.ctl), GA_STATE_DIR=fs(self.d),
                   GA_POLL_S=str(POLL), GA_DEBOUNCE_N=str(DEB), FAKE_LOG=fs(self.log))
        if fail_ppt: env["FAKE_FAIL_PPT"] = "1"
        if fail_fan: env["FAKE_FAIL_FAN"] = "1"
        before = open(self.log).read().splitlines()
        r = subprocess.run([self.bash, fs(SCRIPT), "once"], env=env, capture_output=True, text=True)
        check(r.returncode == 0, f"bash once rc={r.returncode} {r.stderr}")
        return open(self.log).read().splitlines()[len(before):]

# ---------- scenarios ----------
def sc_ac_bat(b):
    check(b.step("AC 80") == [], "debounce first AC")
    check(b.step("AC 80") == calls("balanced"), "AC -> balanced 45W")
    check(b.step("BAT 79") == [], "debounce first BAT")
    check(b.step("BAT 79") == calls("quiet"), "BAT -> quiet 18W")
    b.step("AC 79"); check(b.step("AC 79") == calls("balanced"), "back to AC")
def sc_flap(b):
    got = [x for s in ["AC 50", "BAT 50"] * 4 for x in b.step(s)]
    check(got == [], f"flapping must not write, got {got}")
def sc_dedup(b):
    b.step("AC 90"); b.step("AC 90")
    got = [x for _ in range(10) for x in b.step("AC 90")]
    check(got == [], "repeated AC must not rewrite")
def sc_lowbat(b):
    b.step("BAT 50"); check(b.step("BAT 50") == calls("quiet"), "quiet at 50%")
    b.step("BAT 20"); check(b.step("BAT 20") == calls("lowbat"), "lowbat at 20% -> 15W")
    b.step("BAT 23"); check(b.step("BAT 23") == [], "hysteresis keeps lowbat at 23%")
    b.step("BAT 25"); check(b.step("BAT 25") == calls("quiet"), "leave lowbat at 25%")
    b.step("AC 25"); check(b.step("AC 25") == calls("balanced"), "AC overrides lowbat")
def sc_fail(b):
    b.step("AC 60"); check(b.step("AC 60", fail_ppt=True) == ["ppt 45"], "ppt fail stops before fan")
    check(b.step("AC 60") == [], "backoff blocks immediate retry")
    check(b.step("AC 60") == calls("balanced"), "retry after backoff succeeds")
    check(b.step("AC 60") == [], "no rewrite after recovery")
def sc_fanfail(b):
    b.step("AC 60"); check(b.step("AC 60", fail_fan=True) == calls("balanced"), "fan fail attempts both")
    b.step("AC 60"); check(b.step("AC 60") == calls("balanced"), "fan fail retried")
def sc_unknown(b):
    check([x for _ in range(3) for x in b.step("UNK -1")] == [], "unknown on fresh start: nothing")
    b.step("AC 70"); b.step("AC 70")
    check([x for _ in range(3) for x in b.step("UNK -1")] == [], "unknown keeps current")

SCEN = [sc_ac_bat, sc_flap, sc_dedup, sc_lowbat, sc_fail, sc_fanfail, sc_unknown]

def sc_degrade_model():
    m = Model(); m.step("AC 60"); waits = []
    for _ in range(40):
        if m.step("AC 60", fail_ppt=True): waits.append(m.next_try - m.now)
    check(waits[:3] == [10, 20, 40], f"exponential backoff {waits[:3]}")
    check(max(waits) <= int(C["BACKOFF_MAX"]) and m.fails >= 3, "backoff capped, degraded")

def main():
    check(b"\r" not in open(SCRIPT, "rb").read(), "script has no CR")
    for prof, (ppt, t, p) in PROF.items():
        check(int(C["PPT_MIN"]) == 15 and int(C["PPT_MAX"]) == 65, "PPT limits mirror ABI")
        check(15 <= ppt <= 65, f"{prof} ppt {ppt} in ABI range")
        check(curve_ok(ints(t), ints(p)), f"{prof} fan curve legal")
    check(PROF["quiet"][0] == 18 and PROF["balanced"][0] == 45, "18W/45W targets")
    good_t, good_p = ints(C["FAN_QUIET_T"]), ints(C["FAN_QUIET_P"])
    for bad_t, bad_p, why in [(good_t, good_p[:7] + [99], "98C<100"), (good_t[:7], good_p[:7], "len 7"),
                              ([45, 45] + good_t[2:], good_p, "temp not increasing"),
                              (good_t, [10, 5] + good_p[2:], "duty drop"),
                              ([30, 40, 50, 60, 70, 80, 90, 97], [0, 10, 20, 30, 40, 50, 55, 59], "top<60")]:
        check(not curve_ok(bad_t, bad_p), f"mutation rejected: {why}")
    for sc in SCEN: sc(Model())
    sc_degrade_model()
    bash = find_bash()
    if bash:
        r = subprocess.run([bash, "-n", fs(SCRIPT)], capture_output=True, text=True)
        check(r.returncode == 0, "bash -n " + r.stderr)
        for sc in SCEN: sc(Bash(bash))
        # bash curve_ok parity
        lib = os.path.join(tempfile.mkdtemp(prefix="gaap_lib_"), "lib.sh")
        with open(lib, "w", newline="\n") as f:
            f.write(SRC.split('case "${1:-run}"', 1)[0])
        for t, p in [(good_t, good_p), (good_t, good_p[:7] + [99]), ([45, 45] + good_t[2:], good_p)]:
            r = subprocess.run([bash, "-c", 'source "$1"; curve_ok "$2" "$3"', "x", fs(lib),
                                " ".join(map(str, t)), " ".join(map(str, p))], capture_output=True, text=True)
            check((r.returncode == 0) == curve_ok(t, p), f"bash/python curve_ok parity {t} {p} {r.stderr}")
    print(f"bash integration: {'yes ' + bash if bash else 'SKIPPED (no bash)'}")
    print(f"{TOTAL - FAILS}/{TOTAL} checks passed")
    return 1 if FAILS else 0

if __name__ == "__main__":
    sys.exit(main())
