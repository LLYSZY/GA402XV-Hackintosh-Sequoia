#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

static void logMsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logMsg(const char *fmt, ...) {
    time_t now = time(NULL);
    struct tm tmNow;
    localtime_r(&now, &tmNow);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmNow);
    fprintf(stdout, "[%s] ", ts);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fprintf(stdout, "\n");
    fflush(stdout);
}

static double getBootUptimeSec(void) {
    struct timeval boottime = {0, 0};
    size_t sz = sizeof(boottime);
    int mib[2] = {CTL_KERN, KERN_BOOTTIME};
    if (sysctl(mib, 2, &boottime, &sz, NULL, 0) != 0) {
        return 0.0;
    }
    struct timeval now;
    gettimeofday(&now, NULL);
    return (double)(now.tv_sec - boottime.tv_sec) +
           ((double)(now.tv_usec - boottime.tv_usec) / 1000000.0);
}

static bool inspectEn3(bool *outExists, char *ipBuf, size_t ipBufLen) {
    bool hasValidIpv4 = false;
    bool exists = false;
    if (ipBuf && ipBufLen > 0) {
        ipBuf[0] = '\0';
    }
    struct ifaddrs *ifap = NULL;
    if (getifaddrs(&ifap) != 0 || !ifap) {
        if (outExists) *outExists = false;
        return false;
    }
    for (struct ifaddrs *ifa = ifap; ifa != NULL; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || strcmp(ifa->ifa_name, "en3") != 0) {
            continue;
        }
        exists = true;
        if (ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_INET) {
            const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
            uint32_t addrHost = ntohl(sin->sin_addr.s_addr);
            uint8_t b0 = (uint8_t)((addrHost >> 24) & 0xFFU);
            uint8_t b1 = (uint8_t)((addrHost >> 16) & 0xFFU);
            if (b0 != 0U && !(b0 == 169U && b1 == 254U)) {
                if (ipBuf && ipBufLen > 0) {
                    inet_ntop(AF_INET, &sin->sin_addr, ipBuf, (socklen_t)ipBufLen);
                }
                hasValidIpv4 = true;
                break;
            }
        }
    }
    freeifaddrs(ifap);
    if (outExists) *outExists = exists;
    return hasValidIpv4;
}

static io_service_t findYYPciService(void) {
    CFMutableDictionaryRef match = IOServiceMatching("YYavicAirWiFiLayerPCI");
    io_service_t svc = IO_OBJECT_NULL;
    if (match) {
        svc = IOServiceGetMatchingService(kIOMainPortDefault, match);
    }
    if (svc == IO_OBJECT_NULL) {
        svc = IORegistryEntryFromPath(
            kIOMainPortDefault, "IOService:/IOResources/YYavicAirWiFiLayerPCI");
    }
    return svc;
}

static bool getYYState(char *buf, size_t bufLen) {
    if (buf && bufLen > 0) {
        snprintf(buf, bufLen, "<missing>");
    }
    io_service_t svc = findYYPciService();
    if (svc == IO_OBJECT_NULL) {
        return false;
    }
    CFTypeRef prop = IORegistryEntryCreateCFProperty(svc, CFSTR("yy-state"), kCFAllocatorDefault, 0);
    bool ok = false;
    if (prop && CFGetTypeID(prop) == CFStringGetTypeID()) {
        if (CFStringGetCString((CFStringRef)prop, buf, (CFIndex)bufLen, kCFStringEncodingUTF8)) {
            ok = true;
        }
    }
    if (prop) CFRelease(prop);
    IOObjectRelease(svc);
    return ok;
}

static bool isRadioReady(void) {
    CFMutableDictionaryRef match = IOServiceMatching("YYavicMtkWlan");
    if (!match) {
        return false;
    }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, match);
    if (svc == IO_OBJECT_NULL) {
        return false;
    }
    CFTypeRef prop = IORegistryEntryCreateCFProperty(svc, CFSTR("IOMACAddress"), kCFAllocatorDefault, 0);
    bool ready = false;
    if (prop && CFGetTypeID(prop) == CFDataGetTypeID()) {
        CFDataRef data = (CFDataRef)prop;
        if (CFDataGetLength(data) == 6) {
            const uint8_t *b = CFDataGetBytePtr(data);
            for (int i = 0; i < 6; i++) {
                if (b[i] != 0) {
                    ready = true;
                    break;
                }
            }
        }
    }
    if (prop) CFRelease(prop);
    IOObjectRelease(svc);
    return ready;
}

static io_service_t findWlanPciDevice(void) {
    io_service_t svc = IORegistryEntryFromPath(
        kIOMainPortDefault,
        "IOService:/AppleACPIPlatformExpert/PCI0@0/AppleACPIPCI/GPP6@2,2/IOPP/WLAN@0");
    if (svc != IO_OBJECT_NULL) {
        return svc;
    }

    CFMutableDictionaryRef match = IOServiceMatching("IOPCIDevice");
    if (!match) {
        return IO_OBJECT_NULL;
    }
    io_iterator_t iter = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, match, &iter) != KERN_SUCCESS ||
        iter == IO_OBJECT_NULL) {
        return IO_OBJECT_NULL;
    }
    io_service_t entry = IO_OBJECT_NULL;
    while ((entry = IOIteratorNext(iter)) != IO_OBJECT_NULL) {
        CFTypeRef nameProp = IORegistryEntryCreateCFProperty(entry, CFSTR("IOName"), kCFAllocatorDefault, 0);
        bool matched = false;
        if (nameProp && CFGetTypeID(nameProp) == CFStringGetTypeID()) {
            if (CFStringCompare((CFStringRef)nameProp, CFSTR("pci14c3,616"), 0) == kCFCompareEqualTo ||
                CFStringCompare((CFStringRef)nameProp, CFSTR("pci14c3,7922"), 0) == kCFCompareEqualTo) {
                matched = true;
            }
        }
        if (nameProp) CFRelease(nameProp);
        if (matched) {
            break;
        }
        IOObjectRelease(entry);
    }
    IOObjectRelease(iter);
    return entry;
}

static bool reprobeWlanPci(kern_return_t *krOut) {
    if (isRadioReady()) {
        if (krOut) *krOut = KERN_SUCCESS;
        return true;
    }
    io_service_t wlanSvc = findWlanPciDevice();
    if (wlanSvc == IO_OBJECT_NULL) {
        if (krOut) *krOut = kIOReturnNotFound;
        return false;
    }
    kern_return_t kr = IOServiceRequestProbe(wlanSvc, 0);
    IOObjectRelease(wlanSvc);
    if (krOut) *krOut = kr;
    return kr == KERN_SUCCESS;
}

static bool armSkywalk(kern_return_t *krOut) {
    io_service_t svc = findYYPciService();
    if (svc == IO_OBJECT_NULL) {
        if (krOut) *krOut = kIOReturnNotFound;
        return false;
    }
    kern_return_t kr = IORegistryEntrySetCFProperty(svc, CFSTR("yy-arm"), CFSTR("yyavic-arm-skw"));
    IOObjectRelease(svc);
    if (krOut) *krOut = kr;
    return kr == KERN_SUCCESS;
}

static void clearStaleArmGuard(void) {
    system("/usr/sbin/nvram -d yyavic-arm-guard >/dev/null 2>&1 || true");
}

static void powerCycleEn3(void) {
    logMsg("running single safe Wi-Fi power cycle on en3");
    system("/usr/sbin/networksetup -setairportpower en3 off >/dev/null 2>&1 || true");
    sleep(2);
    system("/usr/sbin/networksetup -setairportpower en3 on >/dev/null 2>&1 || true");
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        bool onceMode = false;
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--once") == 0) {
                onceMode = true;
            }
        }

        if (onceMode) {
            char yyState[128];
            char ip[INET_ADDRSTRLEN];
            bool en3Exists = false;
            getYYState(yyState, sizeof(yyState));
            bool ready = isRadioReady();
            bool hasIp = inspectEn3(&en3Exists, ip, sizeof(ip));
            if (hasIp) {
                logMsg("yy-state=%s radioReady=%d en3_ipv4=%s healthy — no action needed",
                       yyState, ready ? 1 : 0, ip);
            } else {
                logMsg("yy-state=%s radioReady=%d en3Exists=%d en3_ipv4=none",
                       yyState, ready ? 1 : 0, en3Exists ? 1 : 0);
            }
            return 0;
        }

        const time_t startWall = time(NULL);
        int reprobeAttempts = 0;
        time_t lastReprobeWall = 0;
        bool didArm = false;
        bool didPowerCycle = false;

        logMsg("boot watchdog started (uptime=%.1fs)", getBootUptimeSec());

        while ((time(NULL) - startWall) <= 120) {
            char yyState[128];
            char ip[INET_ADDRSTRLEN];
            bool en3Exists = false;
            time_t nowWall = time(NULL);
            double up = getBootUptimeSec();
            getYYState(yyState, sizeof(yyState));
            bool ready = isRadioReady();
            bool hasIp = inspectEn3(&en3Exists, ip, sizeof(ip));

            if (hasIp) {
                logMsg("yy-state=%s radioReady=%d en3_ipv4=%s healthy (uptime=%.1fs)",
                       yyState, ready ? 1 : 0, ip, up);
                if (up >= 85.0 || strcmp(yyState, "armed") == 0) {
                    clearStaleArmGuard();
                }
                return 0;
            }

            if (up >= 25.0 && !ready && reprobeAttempts < 3 &&
                (lastReprobeWall == 0 || (nowWall - lastReprobeWall) >= 15)) {
                kern_return_t kr = KERN_FAILURE;
                bool ok = reprobeWlanPci(&kr);
                reprobeAttempts++;
                lastReprobeWall = nowWall;
                logMsg("recovery reprobeWlanPci attempt=%d ok=%d kr=0x%x (uptime=%.1fs)",
                       reprobeAttempts, ok ? 1 : 0, kr, up);
            } else if (up >= 35.0 && ready && !didArm &&
                       (strcmp(yyState, "auto-arm skipped (guard)") == 0 ||
                        strncmp(yyState, "waiting-for-yyarm", 17) == 0)) {
                kern_return_t kr = KERN_FAILURE;
                bool ok = armSkywalk(&kr);
                didArm = true;
                logMsg("recovery armSkywalk triggered (prev yy-state=%s, ok=%d, kr=0x%x)",
                       yyState, ok ? 1 : 0, kr);
            } else if (up >= 75.0 && strcmp(yyState, "armed") == 0 && en3Exists && !didPowerCycle) {
                didPowerCycle = true;
                powerCycleEn3();
                for (int w = 0; w < 5; w++) {
                    sleep(5);
                    if (inspectEn3(&en3Exists, ip, sizeof(ip))) {
                        getYYState(yyState, sizeof(yyState));
                        logMsg("recovered after en3 cycle: yy-state=%s en3_ipv4=%s (uptime=%.1fs)",
                               yyState, ip, getBootUptimeSec());
                        clearStaleArmGuard();
                        return 0;
                    }
                }
                logMsg("en3 still has no IPv4 25s after power cycle (yy-state=%s)", yyState);
                return 0;
            }

            sleep(5);
        }

        char finalState[128];
        char finalIp[INET_ADDRSTRLEN];
        bool finalExists = false;
        getYYState(finalState, sizeof(finalState));
        if (inspectEn3(&finalExists, finalIp, sizeof(finalIp))) {
            logMsg("healthy at timeout boundary: yy-state=%s en3_ipv4=%s", finalState, finalIp);
            clearStaleArmGuard();
        } else {
            logMsg("watchdog timeout 120s: yy-state=%s radioReady=%d en3Exists=%d en3_ipv4=none",
                   finalState, isRadioReady() ? 1 : 0, finalExists ? 1 : 0);
        }
        return 0;
    }
}
