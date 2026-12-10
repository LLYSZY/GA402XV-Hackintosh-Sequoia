// ga402xvctl - CLI for GA402XVEC. Writes need root + sysctl debug.ga402xvec_write=1.
// Exit: 0 ok, 1 io/driver error, 2 rejected by limits/usage, 3 PPT rolled back, 4 PPT inconsistent.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <IOKit/IOKitLib.h>
#include "../include/ga402xvec_ppt.h"

static io_connect_t gConn;
static int open_drv(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("GA402XVEC"));
    if (!s) { fprintf(stderr, "GA402XVEC not loaded\n"); return -1; }
    kern_return_t r = IOServiceOpen(s, mach_task_self(), 0, &gConn);
    IOObjectRelease(s);
    if (r) { fprintf(stderr, "IOServiceOpen 0x%x\n", r); return -1; }
    return 0;
}
static bool rd_cb(void *ctx, uint32_t id, uint32_t *v) {
    (void)ctx;
    uint64_t in = id, out = 0; uint32_t n = 1;
    if (IOConnectCallScalarMethod(gConn, kGA402XVEC_Read, &in, 1, &out, &n) != KERN_SUCCESS) return false;
    *v = (uint32_t)out; return true;
}
static bool wr_raw(uint32_t id, const uint32_t *v, uint32_t n) {
    if (!ga402xvec_validate_write(id, v, n)) return false;
    uint64_t in[5] = { id };
    for (uint32_t i = 0; i < n; i++) in[i + 1] = v[i];
    kern_return_t r = IOConnectCallScalarMethod(gConn, kGA402XVEC_Write, in, n + 1, NULL, NULL);
    if (r) fprintf(stderr, "write 0x%08x failed 0x%x (writes enabled? root?)\n", id, r);
    return r == KERN_SUCCESS;
}
static bool wr_cb(void *ctx, uint32_t id, uint32_t v) { (void)ctx; return wr_raw(id, &v, 1); }

static int parse_u(const char *s, unsigned long max, uint32_t *out) {
    if (!s || !*s) return -1;
    char *e = NULL; errno = 0;
    unsigned long x = strtoul(s, &e, 10);
    if (errno || *e || s[0] == '-' || s[0] == '+' || x > max) return -1;
    *out = (uint32_t)x; return 0;
}
static void usage(void) {
    puts("ga402xvctl rpm | charge [20-80] | ppt [15-65] | fan cpu|gpu t1..t8 p1..p8");
}
int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    if (open_drv()) return 1;
    uint32_t v;
    if (!strcmp(argv[1], "rpm") && argc == 2) {
        if (rd_cb(NULL, GA_ID_CPU_FAN_RPM, &v) && (v & 0x10000u)) printf("cpu %u rpm\n", (v & 0xFFFFu) * 100);
        if (rd_cb(NULL, GA_ID_GPU_FAN_RPM, &v) && (v & 0x10000u)) printf("gpu %u rpm\n", (v & 0xFFFFu) * 100);
        return 0;
    }
    if (!strcmp(argv[1], "charge") && argc <= 3) {
        if (argc == 2) { if (!rd_cb(NULL, GA_ID_CHARGE_LIMIT, &v)) return 1; printf("charge %u\n", v & 0xFFu); return 0; }
        if (parse_u(argv[2], 100, &v) || !ga402xvec_validate_write(GA_ID_CHARGE_LIMIT, &v, 1)) { fprintf(stderr, "rejected by safety limits\n"); return 2; }
        if (!wr_raw(GA_ID_CHARGE_LIMIT, &v, 1)) return 1;
        puts("ok"); return 0;
    }
    if (!strcmp(argv[1], "ppt") && argc <= 3) {
        if (argc == 2) {
            uint32_t a0 = 0, a3 = 0;
            if (!rd_cb(NULL, GA_ID_PPT_A0, &a0) || !rd_cb(NULL, GA_ID_PPT_A3, &a3)) return 1;
            printf("ppt a0 %u a3 %u\n", a0, a3); return 0;
        }
        if (parse_u(argv[2], 1000, &v)) { fprintf(stderr, "rejected by safety limits\n"); return 2; }
        switch (ga402xvec_ppt_apply(NULL, rd_cb, wr_cb, v)) {
        case GA_PPT_OK:           puts("ok"); return 0;
        case GA_PPT_BAD_VALUE:    fprintf(stderr, "rejected by safety limits\n"); return 2;
        case GA_PPT_READ_FAIL:    fprintf(stderr, "cannot read old A0, nothing written\n"); return 1;
        case GA_PPT_A0_FAIL:      fprintf(stderr, "A0 write failed, nothing changed\n"); return 1;
        case GA_PPT_ROLLED_BACK:  fprintf(stderr, "A3 failed, A0 rolled back\n"); return 3;
        case GA_PPT_INCONSISTENT: fprintf(stderr, "A3 failed AND rollback failed: A0/A3 inconsistent\n"); return 4;
        }
        return 1;
    }
    if (!strcmp(argv[1], "fan") && argc == 19) {
        uint32_t id = !strcmp(argv[2], "cpu") ? GA_ID_CPU_FAN_CURVE : !strcmp(argv[2], "gpu") ? GA_ID_GPU_FAN_CURVE : 0;
        if (!id) { usage(); return 2; }
        uint32_t c[4] = {0};
        for (int i = 0; i < 16; i++) {
            uint32_t x;
            if (parse_u(argv[3 + i], 255, &x)) { fprintf(stderr, "value out of range\n"); return 2; }
            c[i / 4] |= x << (8 * (i % 4));
        }
        if (!ga402xvec_validate_write(id, c, 4)) { fprintf(stderr, "rejected by safety limits\n"); return 2; }
        if (!wr_raw(id, c, 4)) return 1;
        puts("ok"); return 0;
    }
    usage(); return 2;
}
