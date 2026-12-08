#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <inttypes.h>
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    kSelGetPStateFreqs   = 0x01,
    kSelGetCoreFreqs     = 0x02,
    kSelGetPkgTemp       = 0x03,
    kSelGetPkgTelemetry  = 0x04,
    kSelGetCoreLoads     = 0x06,
    kSelGetVersion       = 0x08,
    kSelApplyPowerCtrl   = 0x0a,
    kSelGetCPBState      = 0x0b,
    kSelSetCPBState      = 0x0c,
    kSelGetDynPState     = 0x0d,
    kSelGetHPCPUs        = 0x11,
    kSelGetLowPowerP2    = 0x12,
    kSelSetLowPowerP2    = 0x13,
};

static io_connect_t open_amd_pm(void) {
    CFMutableDictionaryRef match = IOServiceMatching("AMDRyzenCPUPowerManagement");
    if (!match) {
        fprintf(stderr, "error: IOServiceMatching failed\n");
        return IO_OBJECT_NULL;
    }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, match);
    if (!svc) {
        fprintf(stderr, "error: AMDRyzenCPUPowerManagement service not found\n");
        return IO_OBJECT_NULL;
    }
    io_connect_t conn = IO_OBJECT_NULL;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &conn);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "error: IOServiceOpen failed: 0x%08x\n", (unsigned)kr);
        return IO_OBJECT_NULL;
    }
    return conn;
}

static int print_status(io_connect_t conn) {
    char ver[64] = {0};
    size_t sz = sizeof(ver);
    kern_return_t kr = IOConnectCallStructMethod(conn, kSelGetVersion, NULL, 0, ver, &sz);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "error: getVersion failed: 0x%08x\n", (unsigned)kr);
        return 1;
    }

    float pstates[8] = {0};
    sz = sizeof(pstates);
    kern_return_t kr_ps = IOConnectCallStructMethod(conn, kSelGetPStateFreqs, NULL, 0, pstates, &sz);

    float pkg_temp = 0.0f;
    sz = sizeof(pkg_temp);
    kern_return_t kr_temp = IOConnectCallStructMethod(conn, kSelGetPkgTemp, NULL, 0, &pkg_temp, &sz);

    uint64_t phys_cores = 0;
    uint32_t sc_out_cnt = 1;
    float telem[64] = {0};
    sz = sizeof(telem);
    kern_return_t kr_tel = IOConnectCallMethod(
        conn, kSelGetPkgTelemetry, NULL, 0, NULL, 0, &phys_cores, &sc_out_cnt, telem, &sz);

    uint64_t core_cnt = 0;
    uint32_t core_sc_cnt = 1;
    float core_vals[64] = {0};
    sz = sizeof(core_vals);
    kern_return_t kr_cf = IOConnectCallMethod(
        conn, kSelGetCoreFreqs, NULL, 0, NULL, 0, &core_cnt, &core_sc_cnt, core_vals, &sz);

    float core_loads[64] = {0};
    sz = sizeof(core_loads);
    kern_return_t kr_ld = IOConnectCallStructMethod(conn, kSelGetCoreLoads, NULL, 0, core_loads, &sz);

    uint64_t cpb[2] = {0, 0};
    sz = sizeof(cpb);
    kern_return_t kr_cpb = IOConnectCallStructMethod(conn, kSelGetCPBState, NULL, 0, cpb, &sz);

    uint64_t dyn_pstate = 0;
    sz = sizeof(dyn_pstate);
    kern_return_t kr_dyn = IOConnectCallStructMethod(conn, kSelGetDynPState, NULL, 0, &dyn_pstate, &sz);

    uint64_t hp_cpus = 0;
    sz = sizeof(hp_cpus);
    kern_return_t kr_hp = IOConnectCallStructMethod(conn, kSelGetHPCPUs, NULL, 0, &hp_cpus, &sz);

    uint64_t lp2 = 0;
    sz = sizeof(lp2);
    kern_return_t kr_lp2 = IOConnectCallStructMethod(conn, kSelGetLowPowerP2, NULL, 0, &lp2, &sz);

    printf("AMDRyzenCPUPowerManagement: %s\n", ver);
    if (kr_temp == KERN_SUCCESS) {
        printf("CPU Package Temp: %.2f C\n", pkg_temp);
    }
    if (kr_tel == KERN_SUCCESS) {
        printf("CPU Package Power: %.2f W (physCores=%" PRIu64 ", telemTemp=%.2f C)\n",
               telem[0], phys_cores, telem[1]);
        if (phys_cores > 0 && phys_cores <= 32) {
            printf("Core Telemetry:");
            for (uint64_t i = 0; i < phys_cores; i++) {
                printf(" C%" PRIu64 "=%.1f", i, telem[3 + i]);
            }
            printf("\n");
        }
    }
    if (kr_cf == KERN_SUCCESS && core_cnt > 0 && core_cnt <= 32) {
        printf("Core Clocks/Values:");
        for (uint64_t i = 0; i < core_cnt; i++) {
            printf(" C%" PRIu64 "=%.1f", i, core_vals[i]);
        }
        printf("\n");
    }
    if (kr_ld == KERN_SUCCESS && core_cnt > 0 && core_cnt <= 32) {
        printf("Core Avg Loads:");
        for (uint64_t i = 0; i < core_cnt; i++) {
            printf(" C%" PRIu64 "=%.2f", i, core_loads[i]);
        }
        printf("\n");
    }
    if (kr_ps == KERN_SUCCESS) {
        printf("P-State Table (MHz):");
        for (int i = 0; i < 8; i++) {
            if (pstates[i] > 0.0f) {
                printf(" P%d=%.0f", i, pstates[i]);
            }
        }
        printf("\n");
    }
    if (kr_cpb == KERN_SUCCESS) {
        printf("cpbSupported: %" PRIu64 "\ncpbEnabled: %" PRIu64 "\n", cpb[0], cpb[1]);
    }
    if (kr_dyn == KERN_SUCCESS) {
        printf("dynamicPState: %" PRIu64 "\n", dyn_pstate);
    }
    if (kr_lp2 == KERN_SUCCESS) {
        printf("lowPowerP2: %" PRIu64 "\n", lp2);
    }
    if (kr_hp == KERN_SUCCESS) {
        printf("activeHPCPUs: %" PRIu64 "\n", hp_cpus);
    }
    return 0;
}

static int set_cpb(io_connect_t conn, uint64_t val) {
    kern_return_t kr = IOConnectCallScalarMethod(conn, kSelSetCPBState, &val, 1, NULL, NULL);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "error: setCPBState(%" PRIu64 ") failed: 0x%08x\n", val, (unsigned)kr);
        return 1;
    }
    return 0;
}

static int set_lowpower(io_connect_t conn, uint64_t val) {
    kern_return_t kr = IOConnectCallScalarMethod(conn, kSelSetLowPowerP2, &val, 1, NULL, NULL);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "error: setLowPowerP2(%" PRIu64 ") failed: 0x%08x\n", val, (unsigned)kr);
        return 1;
    }
    return 0;
}

static void usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s <status|quiet|balanced|performance|cpb 0|1|lowpower 0|1>\n",
            prog);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    const char *cmd = argv[1];
    io_connect_t conn = open_amd_pm();
    if (!conn) {
        return 1;
    }

    int rc = 0;
    if (strcmp(cmd, "status") == 0) {
        rc = print_status(conn);
    } else if (strcmp(cmd, "quiet") == 0) {
        rc |= set_cpb(conn, 0);
        rc |= set_lowpower(conn, 1);
        rc |= print_status(conn);
    } else if (strcmp(cmd, "balanced") == 0) {
        rc |= set_cpb(conn, 1);
        rc |= set_lowpower(conn, 1);
        rc |= print_status(conn);
    } else if (strcmp(cmd, "performance") == 0) {
        rc |= set_cpb(conn, 1);
        rc |= set_lowpower(conn, 0);
        rc |= print_status(conn);
    } else if (strcmp(cmd, "cpb") == 0 && argc == 3) {
        uint64_t v = (strcmp(argv[2], "1") == 0) ? 1 : 0;
        rc |= set_cpb(conn, v);
        rc |= print_status(conn);
    } else if (strcmp(cmd, "lowpower") == 0 && argc == 3) {
        uint64_t v = (strcmp(argv[2], "1") == 0) ? 1 : 0;
        rc |= set_lowpower(conn, v);
        rc |= print_status(conn);
    } else {
        usage(argv[0]);
        rc = 2;
    }

    IOServiceClose(conn);
    return rc;
}
