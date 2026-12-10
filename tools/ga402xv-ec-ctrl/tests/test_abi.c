#include <stdio.h>
#include "ga402xvec_ppt.h"

static int fails = 0, total = 0;
#define CHECK(c) do { total++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void pack(uint32_t v[4], const uint8_t t[8], const uint8_t p[8]) {
    v[0] = v[1] = v[2] = v[3] = 0;
    for (int i = 0; i < 4; i++) {
        v[0] |= (uint32_t)t[i] << (8 * i); v[1] |= (uint32_t)t[i + 4] << (8 * i);
        v[2] |= (uint32_t)p[i] << (8 * i); v[3] |= (uint32_t)p[i + 4] << (8 * i);
    }
}
static bool w1(uint32_t id, uint32_t x) { return ga402xvec_validate_write(id, &x, 1); }

/* fake EC */
typedef struct { uint32_t a0, a3; int failRead, failA0, failA3, failRollback, a0Writes; } fake;
static bool frd(void *c, uint32_t id, uint32_t *o) { fake *f = c; if (f->failRead) return false; *o = id == GA_ID_PPT_A0 ? f->a0 : f->a3; return true; }
static bool fwr(void *c, uint32_t id, uint32_t v) {
    fake *f = c;
    if (id == GA_ID_PPT_A0) { f->a0Writes++; if (f->failA0) return false; if (f->a0Writes == 2 && f->failRollback) return false; f->a0 = v; return true; }
    if (f->failA3) return false; f->a3 = v; return true;
}

int main(void) {
    /* readable whitelist */
    CHECK(ga402xvec_id_readable(GA_ID_CPU_FAN_RPM));
    CHECK(ga402xvec_id_readable(GA_ID_GPU_FAN_RPM));
    CHECK(ga402xvec_id_readable(GA_ID_CHARGE_LIMIT));
    CHECK(ga402xvec_id_readable(GA_ID_PPT_A0));
    CHECK(ga402xvec_id_readable(GA_ID_PPT_A3));
    CHECK(!ga402xvec_id_readable(GA_ID_CPU_FAN_CURVE));
    CHECK(!ga402xvec_id_readable(GA_ID_GPU_FAN_CURVE));
    CHECK(!ga402xvec_id_readable(0)); CHECK(!ga402xvec_id_readable(0x00120058u)); CHECK(!ga402xvec_id_readable(0xFFFFFFFFu));
    /* writable whitelist */
    CHECK(!w1(GA_ID_CPU_FAN_RPM, 50)); CHECK(!w1(GA_ID_GPU_FAN_RPM, 50)); CHECK(!w1(0x00120058u, 50)); CHECK(!w1(0, 0));
    /* charge 20..80 */
    CHECK(!w1(GA_ID_CHARGE_LIMIT, 19)); CHECK(w1(GA_ID_CHARGE_LIMIT, 20)); CHECK(w1(GA_ID_CHARGE_LIMIT, 60));
    CHECK(w1(GA_ID_CHARGE_LIMIT, 80)); CHECK(!w1(GA_ID_CHARGE_LIMIT, 81)); CHECK(!w1(GA_ID_CHARGE_LIMIT, 100)); CHECK(!w1(GA_ID_CHARGE_LIMIT, 0));
    { uint32_t two[2] = {60, 60}; CHECK(!ga402xvec_validate_write(GA_ID_CHARGE_LIMIT, two, 2)); }
    /* PPT 15..65 both IDs */
    uint32_t ids[2] = {GA_ID_PPT_A0, GA_ID_PPT_A3};
    for (int k = 0; k < 2; k++) {
        CHECK(!w1(ids[k], 14)); CHECK(w1(ids[k], 15)); CHECK(w1(ids[k], 45)); CHECK(w1(ids[k], 65)); CHECK(!w1(ids[k], 66)); CHECK(!w1(ids[k], 0xFFFFFFFFu));
    }
    /* fan curve */
    uint32_t v[4];
    uint8_t tg[8] = {40, 50, 60, 70, 80, 90, 95, 98}, pg[8] = {10, 20, 30, 45, 60, 80, 90, 100};
    pack(v, tg, pg); CHECK(ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); CHECK(ga402xvec_validate_write(GA_ID_GPU_FAN_CURVE, v, 4));
    CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 3));
    { uint8_t t[8] = {40, 50, 50, 70, 80, 90, 95, 98}; pack(v, t, pg); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* temp not strictly increasing */
    { uint8_t t[8] = {40, 60, 50, 70, 80, 90, 95, 98}; pack(v, t, pg); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); }
    { uint8_t p[8] = {10, 20, 15, 45, 60, 80, 90, 100}; pack(v, tg, p); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* duty drops */
    { uint8_t p[8] = {10, 20, 30, 45, 60, 80, 90, 99}; pack(v, tg, p); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* 98C <100% */
    { uint8_t t[8] = {30, 40, 50, 60, 70, 80, 90, 97}, p[8] = {10, 20, 30, 40, 50, 60, 70, 99}; pack(v, t, p); CHECK(ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* 97C ok */
    { uint8_t t[8] = {30, 40, 50, 60, 70, 80, 90, 97}, p[8] = {5, 10, 20, 30, 40, 50, 55, 59}; pack(v, t, p); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* top <60 */
    { uint8_t t[8] = {40, 50, 60, 70, 80, 90, 95, 101}; pack(v, t, pg); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* >TMAX */
    { uint8_t p[8] = {10, 20, 30, 45, 60, 80, 90, 101}; pack(v, tg, p); CHECK(!ga402xvec_validate_write(GA_ID_CPU_FAN_CURVE, v, 4)); } /* duty >100 */
    /* PPT transaction */
    { fake f = {.a0 = 45, .a3 = 45}; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 25) == GA_PPT_OK); CHECK(f.a0 == 25 && f.a3 == 25); }
    { fake f = {.a0 = 45, .a3 = 45}; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 70) == GA_PPT_BAD_VALUE); CHECK(f.a0Writes == 0); }
    { fake f = {.a0 = 45, .a3 = 45}; f.failRead = 1; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 25) == GA_PPT_READ_FAIL); CHECK(f.a0Writes == 0); }
    { fake f = {.a0 = 45, .a3 = 45}; f.failA0 = 1; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 25) == GA_PPT_A0_FAIL); CHECK(f.a0 == 45 && f.a3 == 45); }
    { fake f = {.a0 = 45, .a3 = 45}; f.failA3 = 1; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 25) == GA_PPT_ROLLED_BACK); CHECK(f.a0 == 45 && f.a3 == 45); }
    { fake f = {.a0 = 45, .a3 = 45}; f.failA3 = 1; f.failRollback = 1; CHECK(ga402xvec_ppt_apply(&f, frd, fwr, 25) == GA_PPT_INCONSISTENT); CHECK(f.a0 == 25); }
    printf("%d/%d checks passed\n", total - fails, total);
    return fails ? 1 : 0;
}
