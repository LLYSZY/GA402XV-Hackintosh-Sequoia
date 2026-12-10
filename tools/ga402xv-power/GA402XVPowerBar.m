#import <Cocoa/Cocoa.h>
#import <CoreFoundation/CoreFoundation.h>
#import <IOKit/IOKitLib.h>
#include <inttypes.h>
#include <mach/mach.h>
#include <math.h>
#include <stdint.h>
#include <sys/sysctl.h>
#include "ga402xvec_abi.h"

enum {
    kSelGetPStateFreqs   = 0x01,
    kSelGetCoreFreqs     = 0x02,
    kSelGetPkgTemp       = 0x03,
    kSelGetPkgTelemetry  = 0x04,
    kSelGetVersion       = 0x08,
    kSelGetCPBState      = 0x0b,
    kSelSetCPBState      = 0x0c,
    kSelGetDynPState     = 0x0d,
    kSelGetHPCPUs        = 0x11,
    kSelGetLowPowerP2    = 0x12,
    kSelSetLowPowerP2    = 0x13,
};

typedef struct {
    BOOL connected;
    float pkgTempC;
    float pkgPowerW;
    float minFreqGHz;
    float maxFreqGHz;
    uint64_t physCores;
    uint32_t logicalCPUs;
    uint64_t hpCPUs;
    BOOL cpbSupported;
    BOOL cpbEnabled;
    BOOL lowPowerP2;
} GA402XVTelemetry;

static NSString *const kPrefHasSaved = @"GA402XVHasSavedProfile";
static NSString *const kPrefSavedCPB = @"GA402XVSavedCPB";
static NSString *const kPrefSavedLP2 = @"GA402XVSavedLowPowerP2";
static NSString *const kLaunchAgentLabel = @"local.ga402xv.powerbar";
static NSString *const kNvrmConfPath = @"/Library/GPUBundles/nvmtl/nvrm610.conf";

@interface GA402XVPowerDelegate : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end

@implementation GA402XVPowerDelegate {
    io_connect_t _conn;
    NSStatusItem *_statusItem;
    NSMenu *_menu;
    NSTimer *_pollTimer;

    NSMenuItem *_cpuSummaryItem;
    NSMenuItem *_cpuFlagsItem;
    NSMenuItem *_flipLatchItem;
    NSMenuItem *_gpuConfigItem;

    NSMenuItem *_quietItem;
    NSMenuItem *_balancedItem;
    NSMenuItem *_perfItem;

    NSMenuItem *_cpbToggleItem;
    NSMenuItem *_lp2ToggleItem;
    NSMenuItem *_launchAtLoginItem;

    io_connect_t _ecConn;
    NSMenuItem *_fanItem;
    NSMenuItem *_chargeItem;
    NSMenuItem *_pptItem;
    uint32_t _lastPPTW;

    BOOL _hasLastKnown;
    BOOL _lastCPB;
    BOOL _lastLP2;
}

#pragma mark - IOKit Connection & Telemetry

- (void)closeConnection {
    if (_conn != IO_OBJECT_NULL) {
        IOServiceClose(_conn);
        _conn = IO_OBJECT_NULL;
    }
}

- (BOOL)ensureConnection {
    if (_conn != IO_OBJECT_NULL) {
        return YES;
    }
    CFMutableDictionaryRef match = IOServiceMatching("AMDRyzenCPUPowerManagement");
    if (!match) {
        return NO;
    }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, match);
    if (!svc) {
        return NO;
    }
    io_connect_t conn = IO_OBJECT_NULL;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &conn);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS || conn == IO_OBJECT_NULL) {
        return NO;
    }
    _conn = conn;
    return YES;
}

- (BOOL)callScalarSet:(uint32_t)selector value:(uint64_t)val {
    for (int attempt = 0; attempt < 2; attempt++) {
        if (![self ensureConnection]) {
            return NO;
        }
        kern_return_t kr = IOConnectCallScalarMethod(_conn, selector, &val, 1, NULL, NULL);
        if (kr == KERN_SUCCESS) {
            return YES;
        }
        [self closeConnection];
    }
    return NO;
}

- (BOOL)applyCPB:(BOOL)cpb lowPowerP2:(BOOL)lp2 {
    BOOL ok1 = [self callScalarSet:kSelSetCPBState value:(cpb ? 1ULL : 0ULL)];
    BOOL ok2 = [self callScalarSet:kSelSetLowPowerP2 value:(lp2 ? 1ULL : 0ULL)];
    return ok1 && ok2;
}

- (GA402XVTelemetry)readTelemetry {
    GA402XVTelemetry t;
    memset(&t, 0, sizeof(t));

    for (int attempt = 0; attempt < 2; attempt++) {
        if (![self ensureConnection]) {
            return t;
        }

        char ver[64] = {0};
        size_t sz = sizeof(ver);
        kern_return_t krVer = IOConnectCallStructMethod(_conn, kSelGetVersion, NULL, 0, ver, &sz);
        if (krVer != KERN_SUCCESS) {
            [self closeConnection];
            continue;
        }

        t.connected = YES;

        float pkgTemp = 0.0f;
        sz = sizeof(pkgTemp);
        kern_return_t krTemp = IOConnectCallStructMethod(_conn, kSelGetPkgTemp, NULL, 0, &pkgTemp, &sz);

        uint64_t physCores = 0;
        uint32_t telScCnt = 1;
        float telem[64] = {0};
        sz = sizeof(telem);
        kern_return_t krTel = IOConnectCallMethod(
            _conn, kSelGetPkgTelemetry, NULL, 0, NULL, 0, &physCores, &telScCnt, telem, &sz);

        if (krTel == KERN_SUCCESS) {
            t.pkgPowerW = telem[0];
            t.physCores = physCores;
            t.pkgTempC = (krTemp == KERN_SUCCESS) ? pkgTemp : telem[1];
        } else if (krTemp == KERN_SUCCESS) {
            t.pkgTempC = pkgTemp;
        }

        uint64_t coreCnt = 0;
        uint32_t cfScCnt = 1;
        float coreVals[64] = {0};
        sz = sizeof(coreVals);
        kern_return_t krCF = IOConnectCallMethod(
            _conn, kSelGetCoreFreqs, NULL, 0, NULL, 0, &coreCnt, &cfScCnt, coreVals, &sz);
        if (krCF == KERN_SUCCESS && coreCnt > 0 && coreCnt <= 64) {
            float minMHz = 0.0f;
            float maxMHz = 0.0f;
            for (uint64_t i = 0; i < coreCnt; i++) {
                float f = coreVals[i];
                if (f <= 0.0f) {
                    continue;
                }
                if (minMHz == 0.0f || f < minMHz) {
                    minMHz = f;
                }
                if (f > maxMHz) {
                    maxMHz = f;
                }
            }
            t.minFreqGHz = minMHz / 1000.0f;
            t.maxFreqGHz = maxMHz / 1000.0f;
            if (t.physCores == 0) {
                t.physCores = coreCnt;
            }
        }

        uint64_t cpb[2] = {0, 0};
        sz = sizeof(cpb);
        if (IOConnectCallStructMethod(_conn, kSelGetCPBState, NULL, 0, cpb, &sz) == KERN_SUCCESS) {
            t.cpbSupported = (cpb[0] != 0);
            t.cpbEnabled = (cpb[1] != 0);
        }

        uint64_t lp2 = 0;
        sz = sizeof(lp2);
        if (IOConnectCallStructMethod(_conn, kSelGetLowPowerP2, NULL, 0, &lp2, &sz) == KERN_SUCCESS) {
            t.lowPowerP2 = (lp2 != 0);
        }

        uint64_t hpCPUs = 0;
        sz = sizeof(hpCPUs);
        if (IOConnectCallStructMethod(_conn, kSelGetHPCPUs, NULL, 0, &hpCPUs, &sz) == KERN_SUCCESS) {
            t.hpCPUs = hpCPUs;
        }

        int32_t lcpu = 0;
        size_t lcpuSz = sizeof(lcpu);
        if (sysctlbyname("hw.logicalcpu", &lcpu, &lcpuSz, NULL, 0) == 0 && lcpu > 0) {
            t.logicalCPUs = (uint32_t)lcpu;
        } else if (t.physCores > 0) {
            t.logicalCPUs = (uint32_t)(t.physCores * 2);
        } else {
            t.logicalCPUs = (uint32_t)t.hpCPUs;
        }

        if (!isfinite(t.pkgTempC) || t.pkgTempC < 0.0f) {
            t.pkgTempC = 0.0f;
        }
        if (!isfinite(t.pkgPowerW) || t.pkgPowerW < 0.0f) {
            t.pkgPowerW = 0.0f;
        }

        _hasLastKnown = YES;
        _lastCPB = t.cpbEnabled;
        _lastLP2 = t.lowPowerP2;
        return t;
    }

    return t;
}

#pragma mark - GA402XVEC (fan / charge / PPT)

- (void)closeEC {
    if (_ecConn != IO_OBJECT_NULL) { IOServiceClose(_ecConn); _ecConn = IO_OBJECT_NULL; }
}

- (BOOL)ensureEC {
    if (_ecConn != IO_OBJECT_NULL) return YES;
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("GA402XVEC"));
    if (!svc) return NO;
    io_connect_t c = IO_OBJECT_NULL;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &c);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS) return NO;
    _ecConn = c;
    return YES;
}

- (BOOL)ecRead:(uint32_t)ident value:(uint32_t *)v {
    if (![self ensureEC]) return NO;
    uint64_t in = ident, out = 0; uint32_t n = 1;
    if (IOConnectCallScalarMethod(_ecConn, kGA402XVEC_Read, &in, 1, &out, &n) != KERN_SUCCESS) {
        [self closeEC];
        return NO;
    }
    *v = (uint32_t)out;
    return YES;
}

- (BOOL)ecWrite:(uint32_t)ident value:(uint32_t)v {
    if (!ga402xvec_validate_write(ident, &v, 1)) return NO;
    if (![self ensureEC]) return NO;
    uint64_t in[2] = { ident, v };
    return IOConnectCallScalarMethod(_ecConn, kGA402XVEC_Write, in, 2, NULL, NULL) == KERN_SUCCESS;
}

- (void)ecWriteFailedAlert {
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = @"EC 写入被拒绝";
    a.informativeText = @"需要先执行 sudo sysctl debug.ga402xvec_write=1，且 GA402XVEC 需要管理员权限。";
    [a runModal];
}

- (void)selectCharge:(NSMenuItem *)sender {
    if (![self ecWrite:GA_ID_CHARGE_LIMIT value:(uint32_t)sender.tag]) [self ecWriteFailedAlert];
    [self refreshUI];
}

- (void)selectPPT:(NSMenuItem *)sender {
    uint32_t w = (uint32_t)sender.tag;
    if (![self ecWrite:GA_ID_PPT_A0 value:w]) { [self ecWriteFailedAlert]; [self refreshUI]; return; }
    if (![self ecWrite:GA_ID_PPT_A3 value:w]) {
        /* PPT is not readable (not in read whitelist); roll A0 back to last known-good value */
        if (_lastPPTW != 0) [self ecWrite:GA_ID_PPT_A0 value:_lastPPTW];
        [self ecWriteFailedAlert];
    } else {
        _lastPPTW = w;
    }
    [self refreshUI];
}

- (NSMenuItem *)submenuItem:(NSString *)title values:(NSArray<NSNumber *> *)vals fmt:(NSString *)fmt action:(SEL)act {
    NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
    NSMenu *m = [[NSMenu alloc] initWithTitle:title];
    m.autoenablesItems = NO;
    for (NSNumber *n in vals) {
        NSMenuItem *c = [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:fmt, n.intValue] action:act keyEquivalent:@""];
        c.target = self; c.tag = n.integerValue;
        [m addItem:c];
    }
    it.submenu = m;
    return it;
}

- (void)refreshEC {
    BOOL up = [self ensureEC];
    uint32_t cpu = 0, gpu = 0;
    BOOL okC = up && [self ecRead:GA_ID_CPU_FAN_RPM value:&cpu] && (cpu & 0x10000u);
    BOOL okG = up && [self ecRead:GA_ID_GPU_FAN_RPM value:&gpu] && (gpu & 0x10000u);
    if (okC || okG) {
        _fanItem.title = [NSString stringWithFormat:@"风扇：CPU %u RPM · GPU %u RPM",
                          okC ? (cpu & 0xFFFFu) * 100 : 0, okG ? (gpu & 0xFFFFu) * 100 : 0];
    } else {
        _fanItem.title = up ? @"风扇：读取失败" : @"风扇：GA402XVEC 未加载";
    }
    _chargeItem.enabled = up;
    _pptItem.enabled = up;
}

#pragma mark - System & Config Inspection

- (NSString *)flipLatchSummary {
    int32_t latch = -1;
    size_t len = sizeof(latch);
    if (sysctlbyname("debug.nvrmfb_flip_latch", &latch, &len, NULL, 0) == 0 && len == sizeof(latch)) {
        if (latch > 0) {
            return [NSString stringWithFormat:@"显示锁存：flip_latch = %d（已生效）", latch];
        }
        return [NSString stringWithFormat:@"显示锁存：flip_latch = %d（未启用）", latch];
    }
    return @"显示锁存：flip_latch 未启用或不可用";
}

- (NSString *)gpuConfigSummary {
    NSError *err = nil;
    NSString *contents = [NSString stringWithContentsOfFile:kNvrmConfPath
                                                   encoding:NSUTF8StringEncoding
                                                      error:&err];
    if (!contents) {
        return @"显卡配置：无法读取 nvrm610.conf";
    }

    NSString *boostVal = nil;
    NSString *angleVal = nil;
    NSCharacterSet *ws = [NSCharacterSet whitespaceAndNewlineCharacterSet];
    for (NSString *rawLine in [contents componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]]) {
        NSString *line = [rawLine stringByTrimmingCharactersInSet:ws];
        if (line.length == 0 || [line hasPrefix:@"#"]) {
            continue;
        }
        NSRange eq = [line rangeOfString:@"="];
        if (eq.location == NSNotFound) {
            continue;
        }
        NSString *key = [[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:ws];
        NSString *val = [[line substringFromIndex:eq.location + 1] stringByTrimmingCharactersInSet:ws];
        if ([key isEqualToString:@"BOOST"]) {
            boostVal = val;
        } else if ([key isEqualToString:@"NVMTL_ANGLE_METAL"]) {
            angleVal = val;
        }
    }

    return [NSString stringWithFormat:@"显卡配置：BOOST=%@ · ANGLE Metal=%@（新开/重启应用生效）",
            boostVal ?: @"未设", angleVal ?: @"未设"];
}

- (NSString *)launchAgentPlistPath {
    return [NSHomeDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"Library/LaunchAgents/%@.plist", kLaunchAgentLabel]];
}

- (BOOL)isLaunchAtLoginEnabled {
    return [[NSFileManager defaultManager] fileExistsAtPath:[self launchAgentPlistPath]];
}

#pragma mark - UI Setup & Refresh

- (void)setupStatusItemAndMenu {
    _statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    if (_statusItem.button) {
        _statusItem.button.font = [NSFont monospacedDigitSystemFontOfSize:12.0 weight:NSFontWeightMedium];
        _statusItem.button.title = @"GA402XV --";
        _statusItem.button.toolTip = @"GA402XV Power — 点击切换性能模式与查看状态";
    }

    _menu = [[NSMenu alloc] initWithTitle:@"GA402XV Power"];
    _menu.autoenablesItems = NO;
    _menu.delegate = self;

    NSMenuItem *headerItem = [[NSMenuItem alloc] initWithTitle:@"GA402XV 电源与温控状态"
                                                        action:nil
                                                 keyEquivalent:@""];
    headerItem.enabled = NO;
    [_menu addItem:headerItem];

    _cpuSummaryItem = [[NSMenuItem alloc] initWithTitle:@"CPU：读取中..." action:nil keyEquivalent:@""];
    _cpuSummaryItem.enabled = NO;
    [_menu addItem:_cpuSummaryItem];

    _cpuFlagsItem = [[NSMenuItem alloc] initWithTitle:@"调度：读取中..." action:nil keyEquivalent:@""];
    _cpuFlagsItem.enabled = NO;
    [_menu addItem:_cpuFlagsItem];

    _flipLatchItem = [[NSMenuItem alloc] initWithTitle:@"显示锁存：读取中..." action:nil keyEquivalent:@""];
    _flipLatchItem.enabled = NO;
    [_menu addItem:_flipLatchItem];

    _gpuConfigItem = [[NSMenuItem alloc] initWithTitle:@"显卡配置：读取中..." action:nil keyEquivalent:@""];
    _gpuConfigItem.enabled = NO;
    [_menu addItem:_gpuConfigItem];

    [_menu addItem:[NSMenuItem separatorItem]];

    _quietItem = [[NSMenuItem alloc] initWithTitle:@"安静低温（关睿频 + P2 节能）"
                                            action:@selector(selectQuiet:)
                                     keyEquivalent:@""];
    _quietItem.target = self;
    [_menu addItem:_quietItem];

    _balancedItem = [[NSMenuItem alloc] initWithTitle:@"均衡模式（开睿频 + P2 节能）"
                                               action:@selector(selectBalanced:)
                                        keyEquivalent:@""];
    _balancedItem.target = self;
    [_menu addItem:_balancedItem];

    _perfItem = [[NSMenuItem alloc] initWithTitle:@"性能模式（开睿频 + P1 高频）"
                                           action:@selector(selectPerformance:)
                                    keyEquivalent:@""];
    _perfItem.target = self;
    [_menu addItem:_perfItem];

    [_menu addItem:[NSMenuItem separatorItem]];

    _cpbToggleItem = [[NSMenuItem alloc] initWithTitle:@"CPU 睿频 (Core Performance Boost)"
                                                action:@selector(toggleCPB:)
                                         keyEquivalent:@""];
    _cpbToggleItem.target = self;
    [_menu addItem:_cpbToggleItem];

    _lp2ToggleItem = [[NSMenuItem alloc] initWithTitle:@"低频 P2 调度 (1.6 GHz 节能档)"
                                                action:@selector(toggleLP2:)
                                         keyEquivalent:@""];
    _lp2ToggleItem.target = self;
    [_menu addItem:_lp2ToggleItem];

    [_menu addItem:[NSMenuItem separatorItem]];

    _fanItem = [[NSMenuItem alloc] initWithTitle:@"风扇：读取中..." action:nil keyEquivalent:@""];
    _fanItem.enabled = NO;
    [_menu addItem:_fanItem];
    _chargeItem = [self submenuItem:@"充电上限" values:@[@60, @80] fmt:@"%d%%" action:@selector(selectCharge:)];
    [_menu addItem:_chargeItem];
    _pptItem = [self submenuItem:@"PPT 功耗墙" values:@[@25, @45, @65] fmt:@"%d W" action:@selector(selectPPT:)];
    [_menu addItem:_pptItem];

    [_menu addItem:[NSMenuItem separatorItem]];

    _launchAtLoginItem = [[NSMenuItem alloc] initWithTitle:@"登录时自动启动"
                                                    action:@selector(toggleLaunchAtLogin:)
                                             keyEquivalent:@""];
    _launchAtLoginItem.target = self;
    [_menu addItem:_launchAtLoginItem];

    NSMenuItem *refreshItem = [[NSMenuItem alloc] initWithTitle:@"立即刷新状态"
                                                         action:@selector(refreshNow:)
                                                  keyEquivalent:@""];
    refreshItem.target = self;
    [_menu addItem:refreshItem];

    [_menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:@"退出 GA402XV Power"
                                                      action:@selector(quitApp:)
                                               keyEquivalent:@"q"];
    quitItem.target = self;
    [_menu addItem:quitItem];

    _statusItem.menu = _menu;
}

- (NSString *)modeShortLabelForCPB:(BOOL)cpb lowPowerP2:(BOOL)lp2 {
    if (!cpb && lp2) {
        return @"静音";
    }
    if (cpb && lp2) {
        return @"均衡";
    }
    if (cpb && !lp2) {
        return @"性能";
    }
    return @"自定";
}

- (void)refreshUI {
    GA402XVTelemetry t = [self readTelemetry];

    if (t.connected) {
        NSString *modeLabel = [self modeShortLabelForCPB:t.cpbEnabled lowPowerP2:t.lowPowerP2];
        if (_statusItem.button) {
            _statusItem.button.title = [NSString stringWithFormat:@"%@ %.0f° %.0fW",
                                        modeLabel, t.pkgTempC, t.pkgPowerW];
        }

        if (t.maxFreqGHz > 0.0f) {
            _cpuSummaryItem.title = [NSString stringWithFormat:@"CPU：%.1f °C · %.1f W · 频率 %.2f–%.2f GHz",
                                     t.pkgTempC, t.pkgPowerW, t.minFreqGHz, t.maxFreqGHz];
        } else {
            _cpuSummaryItem.title = [NSString stringWithFormat:@"CPU：%.1f °C · %.1f W",
                                     t.pkgTempC, t.pkgPowerW];
        }

        _cpuFlagsItem.title = [NSString stringWithFormat:@"调度：睿频%@ · P2 节能%@ · 活跃线程 %llu/%u",
                               t.cpbEnabled ? @"开" : @"关",
                               t.lowPowerP2 ? @"开" : @"关",
                               (unsigned long long)t.hpCPUs,
                               t.logicalCPUs];

        _quietItem.state = (!t.cpbEnabled && t.lowPowerP2) ? NSControlStateValueOn : NSControlStateValueOff;
        _balancedItem.state = (t.cpbEnabled && t.lowPowerP2) ? NSControlStateValueOn : NSControlStateValueOff;
        _perfItem.state = (t.cpbEnabled && !t.lowPowerP2) ? NSControlStateValueOn : NSControlStateValueOff;

        _cpbToggleItem.state = t.cpbEnabled ? NSControlStateValueOn : NSControlStateValueOff;
        _lp2ToggleItem.state = t.lowPowerP2 ? NSControlStateValueOn : NSControlStateValueOff;
        _cpbToggleItem.enabled = t.cpbSupported;
        _lp2ToggleItem.enabled = YES;
        _quietItem.enabled = YES;
        _balancedItem.enabled = YES;
        _perfItem.enabled = YES;
    } else {
        if (_statusItem.button) {
            _statusItem.button.title = @"GA402XV --";
        }
        _cpuSummaryItem.title = @"CPU：AMDRyzenCPUPowerManagement 未连接";
        _cpuFlagsItem.title = @"调度：等待电源管理驱动就绪";
        _quietItem.state = NSControlStateValueOff;
        _balancedItem.state = NSControlStateValueOff;
        _perfItem.state = NSControlStateValueOff;
        _cpbToggleItem.state = NSControlStateValueOff;
        _lp2ToggleItem.state = NSControlStateValueOff;
        _cpbToggleItem.enabled = NO;
        _lp2ToggleItem.enabled = NO;
        _quietItem.enabled = NO;
        _balancedItem.enabled = NO;
        _perfItem.enabled = NO;
    }

    [self refreshEC];
    _flipLatchItem.title = [self flipLatchSummary];
    _gpuConfigItem.title = [self gpuConfigSummary];
    _launchAtLoginItem.state = [self isLaunchAtLoginEnabled] ? NSControlStateValueOn : NSControlStateValueOff;
}

#pragma mark - Persistence & Retry Helpers

- (void)saveProfileCPB:(BOOL)cpb lowPowerP2:(BOOL)lp2 {
    NSUserDefaults *defaults = [NSUserDefaults standardUserDefaults];
    [defaults setBool:YES forKey:kPrefHasSaved];
    [defaults setInteger:(cpb ? 1 : 0) forKey:kPrefSavedCPB];
    [defaults setInteger:(lp2 ? 1 : 0) forKey:kPrefSavedLP2];
}

- (void)applySavedProfileWithRetriesRemaining:(NSInteger)retries {
    NSUserDefaults *defaults = [NSUserDefaults standardUserDefaults];
    if (![defaults boolForKey:kPrefHasSaved]) {
        [self refreshUI];
        return;
    }
    BOOL cpb = ([defaults integerForKey:kPrefSavedCPB] != 0);
    BOOL lp2 = ([defaults integerForKey:kPrefSavedLP2] != 0);
    if ([self applyCPB:cpb lowPowerP2:lp2]) {
        [self refreshUI];
        return;
    }
    if (retries > 0) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            [self applySavedProfileWithRetriesRemaining:(retries - 1)];
        });
    } else {
        [self refreshUI];
    }
}

#pragma mark - Actions

- (void)selectProfileCPB:(BOOL)cpb lowPowerP2:(BOOL)lp2 {
    if ([self applyCPB:cpb lowPowerP2:lp2]) {
        [self saveProfileCPB:cpb lowPowerP2:lp2];
    }
    [self refreshUI];
}

- (void)selectQuiet:(id)sender {
    (void)sender;
    [self selectProfileCPB:NO lowPowerP2:YES];
}

- (void)selectBalanced:(id)sender {
    (void)sender;
    [self selectProfileCPB:YES lowPowerP2:YES];
}

- (void)selectPerformance:(id)sender {
    (void)sender;
    [self selectProfileCPB:YES lowPowerP2:NO];
}

- (void)toggleCPB:(id)sender {
    (void)sender;
    GA402XVTelemetry t = [self readTelemetry];
    BOOL currentCPB = t.connected ? t.cpbEnabled : (_hasLastKnown ? _lastCPB : NO);
    BOOL currentLP2 = t.connected ? t.lowPowerP2 : (_hasLastKnown ? _lastLP2 : YES);
    [self selectProfileCPB:(!currentCPB) lowPowerP2:currentLP2];
}

- (void)toggleLP2:(id)sender {
    (void)sender;
    GA402XVTelemetry t = [self readTelemetry];
    BOOL currentCPB = t.connected ? t.cpbEnabled : (_hasLastKnown ? _lastCPB : NO);
    BOOL currentLP2 = t.connected ? t.lowPowerP2 : (_hasLastKnown ? _lastLP2 : YES);
    [self selectProfileCPB:currentCPB lowPowerP2:(!currentLP2)];
}

- (void)toggleLaunchAtLogin:(id)sender {
    (void)sender;
    NSString *plistPath = [self launchAgentPlistPath];
    NSFileManager *fm = [NSFileManager defaultManager];

    if ([fm fileExistsAtPath:plistPath]) {
        [fm removeItemAtPath:plistPath error:nil];
    } else {
        NSString *dir = [plistPath stringByDeletingLastPathComponent];
        [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];

        NSString *execPath = [[NSBundle mainBundle] executablePath];
        if (execPath.length > 0) {
            NSDictionary *plistDict = @{
                @"Label": kLaunchAgentLabel,
                @"ProgramArguments": @[ execPath ],
                @"RunAtLoad": @YES,
                @"ProcessType": @"Interactive"
            };
            NSData *data = [NSPropertyListSerialization dataWithPropertyList:plistDict
                                                                      format:NSPropertyListXMLFormat_v1_0
                                                                     options:0
                                                                       error:nil];
            if (data) {
                [data writeToFile:plistPath options:NSDataWritingAtomic error:nil];
            }
        }
    }
    [self refreshUI];
}

- (void)refreshNow:(id)sender {
    (void)sender;
    [self refreshUI];
}

- (void)quitApp:(id)sender {
    (void)sender;
    [NSApp terminate:nil];
}

#pragma mark - NSMenuDelegate

- (void)menuWillOpen:(NSMenu *)menu {
    (void)menu;
    [self refreshUI];
}

#pragma mark - Sleep / Wake

- (void)handleSystemDidWake:(NSNotification *)note {
    (void)note;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        NSUserDefaults *defaults = [NSUserDefaults standardUserDefaults];
        if ([defaults boolForKey:kPrefHasSaved]) {
            [self applySavedProfileWithRetriesRemaining:3];
        } else if (self->_hasLastKnown) {
            [self applyCPB:self->_lastCPB lowPowerP2:self->_lastLP2];
            [self refreshUI];
        } else {
            [self refreshUI];
        }
    });
}

#pragma mark - NSApplicationDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;

    NSString *bundleID = [[NSBundle mainBundle] bundleIdentifier];
    if (bundleID.length > 0) {
        pid_t selfPID = [[NSProcessInfo processInfo] processIdentifier];
        NSArray<NSRunningApplication *> *others =
            [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleID];
        for (NSRunningApplication *app in others) {
            if (app.processIdentifier != selfPID) {
                [NSApp terminate:nil];
                return;
            }
        }
    }

    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [self setupStatusItemAndMenu];

    if ([[NSUserDefaults standardUserDefaults] boolForKey:kPrefHasSaved]) {
        [self applySavedProfileWithRetriesRemaining:5];
    } else {
        [self refreshUI];
    }

    _pollTimer = [NSTimer timerWithTimeInterval:3.0
                                         target:self
                                       selector:@selector(refreshNow:)
                                       userInfo:nil
                                        repeats:YES];
    [[NSRunLoop mainRunLoop] addTimer:_pollTimer forMode:NSRunLoopCommonModes];

    [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
                                                           selector:@selector(handleSystemDidWake:)
                                                               name:NSWorkspaceDidWakeNotification
                                                             object:nil];
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    [_pollTimer invalidate];
    _pollTimer = nil;
    [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:self];
    [self closeConnection];
    [self closeEC];
}

@end

int main(int argc, const char *argv[]) {
    (void)argc;
    (void)argv;
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        GA402XVPowerDelegate *delegate = [[GA402XVPowerDelegate alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
