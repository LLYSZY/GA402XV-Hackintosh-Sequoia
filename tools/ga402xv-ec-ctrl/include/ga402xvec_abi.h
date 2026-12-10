// Shared kernel/user ABI + safety limits for GA402XVEC. Pure C, usable from kext and CLI.
#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { kGA402XVEC_Read = 0, kGA402XVEC_Write = 1 };

#define GA_ID_CPU_FAN_RPM   0x00110013u /* DSTS: low16*100 RPM, bit16 present */
#define GA_ID_GPU_FAN_RPM   0x00110014u
#define GA_ID_CPU_FAN_CURVE 0x00110024u /* DEVS: t0-3, t4-7, p0-3, p4-7 */
#define GA_ID_GPU_FAN_CURVE 0x00110025u
#define GA_ID_PPT_A0        0x001200A0u /* DEVS: watts (SPLX -> M6F1) */
#define GA_ID_PPT_A3        0x001200A3u /* DEVS: watts (SPLX -> M6F0) */
#define GA_ID_CHARGE_LIMIT  0x00120057u /* DEVS: percent, DSDT caps 0x50 */

#define GA_PPT_MIN_W 15u
#define GA_PPT_MAX_W 65u
#define GA_CHG_MIN   20u
#define GA_CHG_MAX   80u
#define GA_FAN_TMAX  100u
#define GA_FAN_HOT_T 98u   /* any point >= this must be 100% duty */

static inline bool ga402xvec_id_readable(uint32_t id) {
    return id == GA_ID_CPU_FAN_RPM || id == GA_ID_GPU_FAN_RPM || id == GA_ID_CHARGE_LIMIT ||
           id == GA_ID_PPT_A0 || id == GA_ID_PPT_A3; /* PPT readable for rollback */
}

/* curve: 8 temps (degC) and 8 duty (0..100 %) packed 4 bytes per dword, little endian */
static inline bool ga402xvec_curve_ok(const uint32_t v[4]) {
    uint8_t t[8], p[8];
    for (int i = 0; i < 4; i++) {
        t[i] = (uint8_t)(v[0] >> (8 * i)); t[i + 4] = (uint8_t)(v[1] >> (8 * i));
        p[i] = (uint8_t)(v[2] >> (8 * i)); p[i + 4] = (uint8_t)(v[3] >> (8 * i));
    }
    for (int i = 0; i < 8; i++) {
        if (t[i] > GA_FAN_TMAX || p[i] > 100) return false;
        if (i && (t[i] <= t[i - 1] || p[i] < p[i - 1])) return false;
        if (t[i] >= GA_FAN_HOT_T && p[i] < 100) return false;
    }
    return p[7] >= 60; /* top point must spin hard */
}

static inline bool ga402xvec_validate_write(uint32_t id, const uint32_t *v, uint32_t n) {
    switch (id) {
    case GA_ID_CHARGE_LIMIT: return n == 1 && v[0] >= GA_CHG_MIN && v[0] <= GA_CHG_MAX;
    case GA_ID_PPT_A0:
    case GA_ID_PPT_A3:       return n == 1 && v[0] >= GA_PPT_MIN_W && v[0] <= GA_PPT_MAX_W;
    case GA_ID_CPU_FAN_CURVE:
    case GA_ID_GPU_FAN_CURVE: return n == 4 && ga402xvec_curve_ok(v);
    default: return false;
    }
}
