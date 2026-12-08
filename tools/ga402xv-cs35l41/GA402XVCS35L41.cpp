#include "GA402XVCS35L41.hpp"
#include "CS35L41FirmwareData.hpp"

#include <IOKit/IOLib.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <libkern/OSByteOrder.h>

#define super IOService
OSDefineMetaClassAndStructors(GA402XVCS35L41, IOService)

#define LOG(fmt, ...) IOLog("GA402XVCS35L41: " fmt "\n", ##__VA_ARGS__)

static constexpr uint64_t kAmdGpioMmioBase = 0xFED81500ULL;
static constexpr uint64_t kAmdGpioMmioSize = 0x400ULL;
static constexpr uint32_t kAmdGpioPinStsBit = (1U << 16);
static constexpr uint32_t kAmdGpioOutValBit = (1U << 22);
static constexpr uint32_t kAmdGpioOutEnBit  = (1U << 23);

// Synopsys DesignWare I2C controller register offsets & masks (AMDI0010 I2CD)
static constexpr uint32_t DW_IC_CON                 = 0x00U;
static constexpr uint32_t DW_IC_TAR                 = 0x04U;
static constexpr uint32_t DW_IC_DATA_CMD            = 0x10U;
static constexpr uint32_t DW_IC_SS_SCL_HCNT         = 0x14U;
static constexpr uint32_t DW_IC_SS_SCL_LCNT         = 0x18U;
static constexpr uint32_t DW_IC_FS_SCL_HCNT         = 0x1CU;
static constexpr uint32_t DW_IC_FS_SCL_LCNT         = 0x20U;
static constexpr uint32_t DW_IC_INTR_MASK           = 0x30U;
static constexpr uint32_t DW_IC_RAW_INTR_STAT       = 0x34U;
static constexpr uint32_t DW_IC_RX_TL               = 0x38U;
static constexpr uint32_t DW_IC_TX_TL               = 0x3CU;
static constexpr uint32_t DW_IC_CLR_INTR            = 0x40U;
static constexpr uint32_t DW_IC_CLR_TX_ABRT         = 0x54U;
static constexpr uint32_t DW_IC_ENABLE              = 0x6CU;
static constexpr uint32_t DW_IC_STATUS              = 0x70U;
static constexpr uint32_t DW_IC_SDA_HOLD            = 0x7CU;
static constexpr uint32_t DW_IC_TX_ABRT_SOURCE      = 0x80U;
static constexpr uint32_t DW_IC_ENABLE_STATUS       = 0x9CU;
static constexpr uint32_t DW_IC_COMP_PARAM_1        = 0xF4U;
static constexpr uint32_t DW_IC_COMP_TYPE           = 0xFCU;

static constexpr uint32_t DW_IC_CON_MASTER_FAST     = 0x65U; // MASTER | FAST | RESTART_EN | SLAVE_DISABLE
static constexpr uint32_t DW_IC_DATA_CMD_READ       = 0x100U;
static constexpr uint32_t DW_IC_DATA_CMD_STOP       = 0x200U;
static constexpr uint32_t DW_IC_DATA_CMD_RESTART    = 0x400U;
static constexpr uint32_t DW_IC_INTR_TX_ABRT        = 0x40U;
static constexpr uint32_t DW_IC_STATUS_TFNF         = 0x02U;
static constexpr uint32_t DW_IC_STATUS_TFE          = 0x04U;
static constexpr uint32_t DW_IC_STATUS_RFNE         = 0x08U;
static constexpr uint32_t DW_IC_STATUS_MST_ACTIVITY = 0x20U;
static constexpr uint32_t DW_IC_COMP_TYPE_MAGIC     = 0x44570140U;

static constexpr uint32_t kPollIntervalMs   = 100U;
static constexpr uint32_t kIdleHangTicks    = 30U; // 3.0s idle hang before muting/standby
static constexpr size_t   kI2cChunkBytes    = 128U;

static IOPMPowerState gPowerStates[2] = {
    { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 1, kIOPMPowerOn | kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static uint32_t readLE32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static uint16_t readLE16(const uint8_t *p) {
    return static_cast<uint16_t>(
        static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8));
}

static void writeBE32(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[3] = static_cast<uint8_t>(v & 0xFFU);
}

static uint32_t readBE32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

bool GA402XVCS35L41::init(OSDictionary *dictionary) {
    if (!super::init(dictionary)) {
        return false;
    }
    return true;
}

IOService *GA402XVCS35L41::probe(IOService *provider, SInt32 *score) {
    if (!provider || !super::probe(provider, score)) {
        return nullptr;
    }
    if (!provider->metaCast("VoodooI2CDeviceNub")) {
        return nullptr;
    }
    OSString *ioName = OSDynamicCast(OSString, provider->getProperty("IOName"));
    if (!ioName || !ioName->isEqualTo("CSC3551")) {
        return nullptr;
    }
    if (score) {
        *score = 10000;
    }
    return this;
}

bool GA402XVCS35L41::start(IOService *provider) {
    if (!provider || !super::start(provider)) {
        return false;
    }
    fProvider = provider;

    OSObject *acpiProp = provider->getProperty("acpi-device");
    fAcpiDev = OSDynamicCast(IOACPIPlatformDevice, acpiProp);
    if (!fAcpiDev) {
        LOG("missing acpi-device property on CSC3551 nub");
        return false;
    }
    fAcpiDev->retain();

    if (provider->open(this)) {
        fProviderOpened = true;
    }

    fLock = IOLockAlloc();
    if (!fLock) {
        stop(provider);
        return false;
    }

    // Read subsystem ID, _CRS I2C/GPIO resources, and optional _DSD hints
    fSubsysId = readSubsystemId();
    if (!parseAcpiResources()) {
        LOG("ACPI _CRS yielded no I2C addresses, falling back to 0x40/0x41");
        fNumAmps = 2;
        fAmps[0].i2cAddr = 0x40;
        fAmps[1].i2cAddr = 0x41;
    }
    for (uint8_t i = 0; i < fNumAmps; i++) {
        fAmps[i].spkPos = (i == 0) ? 0 : 1; // Left, Right
        fAmps[i].gpio1Func = CS35L41_GPIO1_HIZ;
        fAmps[i].gpio2Func = CS35L41_GPIO2_INT_OPEN_DRAIN;
        fAmps[i].bstIndNh = 1000;
        fAmps[i].bstIpkMa = 4500;
        fAmps[i].bstCapUf = 24;
    }
    parseAcpiDsd();

    // Map I2CD Synopsys DesignWare MMIO and AMDI0030 GPIO MMIO safely
    if (!mapI2cMmio(provider)) {
        stop(provider);
        return false;
    }
    mapAmdGpio();

    IOLockLock(fLock);
    initializeAllLocked();
    IOLockUnlock(fLock);

    publishRegistryMetadata();

    // WorkLoop + 100 ms AudioEngine monitor timer
    fWorkLoop = IOWorkLoop::workLoop();
    if (fWorkLoop) {
        fTimer = IOTimerEventSource::timerEventSource(this, &GA402XVCS35L41::sPollTimerFired);
        if (fTimer) {
            if (fWorkLoop->addEventSource(fTimer) == kIOReturnSuccess) {
                fTimer->setTimeoutMS(kPollIntervalMs);
            } else {
                fTimer->release();
                fTimer = nullptr;
            }
        }
    }

    // Power management for sleep/wake re-initialization
    PMinit();
    provider->joinPMtree(this);
    registerPowerDriver(this, gPowerStates, 2);

    setProperty("IOUserClientClass", "GA402XVCS35L41UserClient");
    registerService();

    LOG("started: subsys=0x%08x amps=%u spkid=%d dsp=[%d,%d]",
        fSubsysId, fNumAmps, fSpkidVal,
        fAmps[0].dspRunning ? 1 : 0, fAmps[1].dspRunning ? 1 : 0);
    return true;
}

void GA402XVCS35L41::stop(IOService *provider) {
    fStopping = true;
    if (fTimer) {
        fTimer->cancelTimeout();
        if (fWorkLoop) {
            fWorkLoop->removeEventSource(fTimer);
        }
        fTimer->release();
        fTimer = nullptr;
    }
    if (fWorkLoop) {
        fWorkLoop->release();
        fWorkLoop = nullptr;
    }

    if (fLock) {
        IOLockLock(fLock);
        if (fActivePlayback) {
            stopPlaybackLocked();
        }
        IOLockUnlock(fLock);
    }

    PMstop();
    unmapAmdGpio();
    unmapI2cMmio();

    if (fProviderOpened && fProvider) {
        fProvider->close(this);
        fProviderOpened = false;
    }
    if (fAcpiDev) {
        fAcpiDev->release();
        fAcpiDev = nullptr;
    }
    if (fLock) {
        IOLockFree(fLock);
        fLock = nullptr;
    }
    super::stop(provider);
}

void GA402XVCS35L41::free() {
    super::free();
}

IOReturn GA402XVCS35L41::setPowerState(unsigned long ordinal, IOService *whatDevice) {
    (void)whatDevice;
    if (fStopping || !fLock) {
        return kIOPMAckImplied;
    }
    if (ordinal == 0) {
        IOLockLock(fLock);
        fSleeping = true;
        if (fTimer) {
            fTimer->cancelTimeout();
        }
        if (fActivePlayback) {
            stopPlaybackLocked();
        }
        IOLockUnlock(fLock);
    } else if (ordinal == 1) {
        bool needReinit = false;
        IOLockLock(fLock);
        if (fSleeping) {
            fSleeping = false;
            needReinit = true;
        }
        IOLockUnlock(fLock);

        if (needReinit) {
            IOSleep(150);
            IOLockLock(fLock);
            if (!fStopping) {
                initializeAllLocked();
                publishRegistryMetadata();
                if (fTimer) {
                    fTimer->setTimeoutMS(kPollIntervalMs);
                }
            }
            IOLockUnlock(fLock);
        }
    }
    return kIOPMAckImplied;
}

uint32_t GA402XVCS35L41::readSubsystemId() {
    if (!fAcpiDev) {
        return 0x10431463U;
    }
    OSObject *obj = nullptr;
    if (fAcpiDev->evaluateObject("_SUB", &obj) == kIOReturnSuccess && obj) {
        OSString *s = OSDynamicCast(OSString, obj);
        if (s && s->getLength() >= 8) {
            const char *c = s->getCStringNoCopy();
            uint32_t val = 0;
            bool ok = true;
            for (int i = 0; i < 8; i++) {
                char ch = c[i];
                uint32_t nib = 0;
                if (ch >= '0' && ch <= '9') nib = static_cast<uint32_t>(ch - '0');
                else if (ch >= 'a' && ch <= 'f') nib = static_cast<uint32_t>(ch - 'a' + 10);
                else if (ch >= 'A' && ch <= 'F') nib = static_cast<uint32_t>(ch - 'A' + 10);
                else { ok = false; break; }
                val = (val << 4) | nib;
            }
            obj->release();
            if (ok && val != 0) {
                return val;
            }
        } else {
            OSNumber *n = OSDynamicCast(OSNumber, obj);
            uint32_t val = n ? n->unsigned32BitValue() : 0;
            obj->release();
            if (val != 0) {
                return val;
            }
        }
    }
    return 0x10431463U;
}

bool GA402XVCS35L41::parseAcpiResources() {
    if (!fAcpiDev) {
        return false;
    }
    OSObject *crsObj = nullptr;
    if (fAcpiDev->evaluateObject("_CRS", &crsObj) != kIOReturnSuccess || !crsObj) {
        return false;
    }
    OSData *data = OSDynamicCast(OSData, crsObj);
    if (!data) {
        crsObj->release();
        return false;
    }

    const uint8_t *raw = static_cast<const uint8_t *>(data->getBytesNoCopy());
    const size_t len = data->getLength();
    size_t pos = 0;

    fNumAmps = 0;
    fNumGpioPins = 0;

    while (pos < len) {
        uint8_t tag = raw[pos];
        if ((tag & 0x80U) == 0U) {
            size_t smallLen = 1U + (tag & 0x07U);
            if (tag == 0x79U || pos + smallLen > len) {
                break;
            }
            pos += smallLen;
            continue;
        }

        if (pos + 3U > len) {
            break;
        }
        uint16_t bodyLen = readLE16(&raw[pos + 1]);
        size_t totalLen = 3U + bodyLen;
        if (pos + totalLen > len) {
            break;
        }

        if (tag == 0x8EU && totalLen >= 18U) {
            // ACPI 6.x GenericSerialBus: byte[5] == 0x01 -> I2CSerialBusV2
            uint8_t busType = raw[pos + 5];
            if (busType == 0x01U) {
                uint16_t addr = readLE16(&raw[pos + 16]);
                bool dup = false;
                for (uint8_t k = 0; k < fNumAmps; k++) {
                    if (fAmps[k].i2cAddr == addr) {
                        dup = true;
                        break;
                    }
                }
                if (!dup && fNumAmps < kGA402XVMaxAmps && addr > 0 && addr < 0x80U) {
                    fAmps[fNumAmps].i2cAddr = static_cast<uint8_t>(addr);
                    fNumAmps++;
                }
            }
        } else if (tag == 0x8CU && totalLen >= 21U) {
            // ACPI 6.x GPIO Connection Descriptor
            uint8_t connType = raw[pos + 4];
            uint16_t ioFlags = readLE16(&raw[pos + 7]);
            uint8_t ioRestrict = static_cast<uint8_t>(ioFlags & 0x03U);
            uint16_t pinTblOff = readLE16(&raw[pos + 14]);
            uint16_t resSrcOff = readLE16(&raw[pos + 17]);
            if (pinTblOff >= 19U && resSrcOff >= pinTblOff + 2U && resSrcOff <= totalLen) {
                for (size_t p = pinTblOff; p + 2U <= resSrcOff; p += 2U) {
                    uint16_t pin = readLE16(&raw[pos + p]);
                    if (fNumGpioPins < kGA402XVMaxGpioPins) {
                        fGpioPins[fNumGpioPins] = pin;
                        fGpioTypes[fNumGpioPins] = connType;
                        fGpioRestrict[fNumGpioPins] = ioRestrict;
                        fNumGpioPins++;
                    }
                }
            }
        }

        pos += totalLen;
    }

    crsObj->release();

    // Default GPIO indices match GA402XV ("10431463"): crs[0]=reset, crs[1]=spkid
    fResetCrsIdx = 0;
    fSpkidCrsIdx = 1;
    for (uint8_t i = 0; i < fNumGpioPins; i++) {
        if (fResetPin == 0xFFU && fGpioTypes[i] == 0x01U && fGpioRestrict[i] != 1U) {
            fResetPin = static_cast<uint8_t>(fGpioPins[i]);
            fResetCrsIdx = i;
        } else if (fSpkidPin == 0xFFU && fGpioTypes[i] == 0x01U && i != fResetCrsIdx) {
            fSpkidPin = static_cast<uint8_t>(fGpioPins[i]);
            fSpkidCrsIdx = i;
        }
    }

    return fNumAmps > 0;
}

static void extractDsdUint32Array(OSObject *val, int32_t *outArr, size_t maxCount) {
    OSArray *arr = OSDynamicCast(OSArray, val);
    if (arr) {
        size_t n = arr->getCount();
        if (n > maxCount) n = maxCount;
        for (size_t i = 0; i < n; i++) {
            OSNumber *num = OSDynamicCast(OSNumber, arr->getObject(static_cast<unsigned int>(i)));
            if (num) {
                outArr[i] = static_cast<int32_t>(num->unsigned32BitValue());
            }
        }
        return;
    }
    OSNumber *single = OSDynamicCast(OSNumber, val);
    if (single && maxCount >= 1) {
        outArr[0] = static_cast<int32_t>(single->unsigned32BitValue());
    }
}

void GA402XVCS35L41::parseAcpiDsd() {
    if (!fAcpiDev) {
        return;
    }
    OSObject *dsdObj = nullptr;
    if (fAcpiDev->evaluateObject("_DSD", &dsdObj) != kIOReturnSuccess || !dsdObj) {
        return;
    }
    OSArray *top = OSDynamicCast(OSArray, dsdObj);
    if (!top) {
        dsdObj->release();
        return;
    }

    for (unsigned int i = 0; i + 1 < top->getCount(); i += 2) {
        OSArray *propList = OSDynamicCast(OSArray, top->getObject(i + 1));
        if (!propList) {
            continue;
        }
        for (unsigned int j = 0; j < propList->getCount(); j++) {
            OSArray *kv = OSDynamicCast(OSArray, propList->getObject(j));
            if (!kv || kv->getCount() < 2) {
                continue;
            }
            OSString *key = OSDynamicCast(OSString, kv->getObject(0));
            OSObject *val = kv->getObject(1);
            if (!key || !val) {
                continue;
            }
            fHasDsd = true;
            int32_t vals[kGA402XVMaxAmps] = { -1, -1 };
            if (key->isEqualTo("cirrus,speaker-position")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] == 0 || vals[a] == 1) {
                        fAmps[a].spkPos = static_cast<uint8_t>(vals[a]);
                    }
                }
            } else if (key->isEqualTo("cirrus,gpio1-func")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] >= 0) {
                        // DSD: 0=NOT_USED(HiZ), 1=VSPK_SWITCH->GPIO(1), 3=SYNC->MDSYNC(2)
                        if (vals[a] == 3) fAmps[a].gpio1Func = CS35L41_GPIO1_MDSYNC;
                        else if (vals[a] == 1) fAmps[a].gpio1Func = CS35L41_GPIO1_GPIO;
                        else fAmps[a].gpio1Func = CS35L41_GPIO1_HIZ;
                    }
                }
            } else if (key->isEqualTo("cirrus,gpio2-func")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] >= 0) {
                        // DSD 2 = CS35L41_INTERRUPT -> CS35L41_GPIO2_INT_OPEN_DRAIN (2)
                        fAmps[a].gpio2Func = (vals[a] == 2) ? CS35L41_GPIO2_INT_OPEN_DRAIN
                                                            : static_cast<uint32_t>(vals[a]);
                    }
                }
            } else if (key->isEqualTo("cirrus,boost-ind-nanohenry")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] > 0) fAmps[a].bstIndNh = vals[a];
                }
            } else if (key->isEqualTo("cirrus,boost-peak-milliamp")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] > 0) fAmps[a].bstIpkMa = vals[a];
                }
            } else if (key->isEqualTo("cirrus,boost-cap-microfarad")) {
                extractDsdUint32Array(val, vals, kGA402XVMaxAmps);
                for (uint8_t a = 0; a < fNumAmps; a++) {
                    if (vals[a] > 0) fAmps[a].bstCapUf = vals[a];
                }
            }
        }
    }

    dsdObj->release();
}

bool GA402XVCS35L41::mapAmdGpio() {
    fGpioDesc = IOMemoryDescriptor::withPhysicalAddress(
        kAmdGpioMmioBase, kAmdGpioMmioSize, kIODirectionInOut);
    if (!fGpioDesc) {
        return false;
    }
    fGpioMap = fGpioDesc->map(kIOMapInhibitCache);
    if (!fGpioMap) {
        fGpioDesc->release();
        fGpioDesc = nullptr;
        return false;
    }
    fGpioBase = reinterpret_cast<volatile uint32_t *>(fGpioMap->getVirtualAddress());
    for (uint8_t i = 0; i < fNumGpioPins; i++) {
        if (fGpioPins[i] < 256U) {
            fGpioInitReg[i] = readAmdGpioReg(fGpioPins[i]);
        }
    }
    return fGpioBase != nullptr;
}

void GA402XVCS35L41::unmapAmdGpio() {
    fGpioBase = nullptr;
    if (fGpioMap) {
        fGpioMap->release();
        fGpioMap = nullptr;
    }
    if (fGpioDesc) {
        fGpioDesc->release();
        fGpioDesc = nullptr;
    }
}

uint32_t GA402XVCS35L41::readAmdGpioReg(uint16_t pin) {
    if (!fGpioBase || pin >= 256U) {
        return 0;
    }
    OSSynchronizeIO();
    return fGpioBase[pin];
}

void GA402XVCS35L41::writeAmdGpioReg(uint16_t pin, uint32_t val) {
    if (!fGpioBase || pin >= 256U) {
        return;
    }
    fGpioBase[pin] = val;
    OSSynchronizeIO();
}

void GA402XVCS35L41::pulseResetGpio() {
    if (!fGpioBase || fResetPin == 0xFFU) {
        return;
    }
    uint32_t reg = readAmdGpioReg(fResetPin);
    reg |= kAmdGpioOutEnBit;
    reg &= ~kAmdGpioOutValBit;
    writeAmdGpioReg(fResetPin, reg);
    IOSleep(3);
    reg |= kAmdGpioOutValBit;
    writeAmdGpioReg(fResetPin, reg);
    IOSleep(5);
}

int32_t GA402XVCS35L41::readSpkidGpio() {
    if (!fGpioBase || fSpkidPin == 0xFFU) {
        return 0;
    }
    uint32_t reg = readAmdGpioReg(fSpkidPin);
    return (reg & kAmdGpioPinStsBit) ? 1 : 0;
}

uint32_t GA402XVCS35L41::dwRead(uint32_t off) {
    OSSynchronizeIO();
    return fI2cBase[off >> 2];
}

void GA402XVCS35L41::dwWrite(uint32_t off, uint32_t val) {
    fI2cBase[off >> 2] = val;
    OSSynchronizeIO();
}

IOReturn GA402XVCS35L41::dwToggleEnable(bool enable) {
    if (!fI2cBase) {
        return kIOReturnNotReady;
    }
    const uint32_t target = enable ? 1U : 0U;
    for (int i = 0; i < 200; i++) {
        dwWrite(DW_IC_ENABLE, target);
        if ((dwRead(DW_IC_ENABLE_STATUS) & 1U) == target) {
            return kIOReturnSuccess;
        }
        IODelay(25);
    }
    return kIOReturnTimeout;
}

void GA402XVCS35L41::dwProgramTimings() {
    dwWrite(DW_IC_SS_SCL_HCNT, fSsHcnt);
    dwWrite(DW_IC_SS_SCL_LCNT, fSsLcnt);
    dwWrite(DW_IC_FS_SCL_HCNT, fFsHcnt);
    dwWrite(DW_IC_FS_SCL_LCNT, fFsLcnt);
    dwWrite(DW_IC_SDA_HOLD, fSdaHold);
    dwWrite(DW_IC_RX_TL, 0U);
    dwWrite(DW_IC_TX_TL, fTxFifoDepth / 2U);
    dwWrite(DW_IC_CON, DW_IC_CON_MASTER_FAST);
}

bool GA402XVCS35L41::mapI2cMmio(IOService *provider) {
    IOService *anc = provider ? provider->getProvider() : nullptr;
    for (int hop = 0; anc && hop < 6; hop++, anc = anc->getProvider()) {
        if (anc->metaCast("VoodooI2CControllerDriver")) {
            OSDictionary *bc = OSDynamicCast(OSDictionary, anc->getProperty("BusConfig"));
            if (bc) {
                auto readCfg = [bc](const char *key, uint32_t *dst) {
                    OSNumber *n = OSDynamicCast(OSNumber, bc->getObject(key));
                    if (n && n->unsigned32BitValue() != 0U) {
                        *dst = n->unsigned32BitValue();
                    }
                };
                readCfg("SS_HCNT", &fSsHcnt);
                readCfg("SS_LCNT", &fSsLcnt);
                readCfg("FS_HCNT", &fFsHcnt);
                readCfg("FS_LCNT", &fFsLcnt);
                readCfg("SDA_HOLD", &fSdaHold);
            }
        }
        IOACPIPlatformDevice *busAcpi = OSDynamicCast(IOACPIPlatformDevice, anc);
        if (busAcpi) {
            IODeviceMemory *mem = busAcpi->getDeviceMemoryWithIndex(0);
            if (mem && mem->getLength() >= 0x100U) {
                fI2cPhysAddr = mem->getPhysicalAddress();
                fI2cPhysLen  = mem->getLength();
            }
            break;
        }
    }

    fI2cDesc = IOMemoryDescriptor::withPhysicalAddress(
        fI2cPhysAddr, fI2cPhysLen, kIODirectionInOut);
    if (!fI2cDesc) {
        LOG("failed to allocate IOMemoryDescriptor for I2C phys=0x%llx", fI2cPhysAddr);
        return false;
    }
    fI2cMap = fI2cDesc->map(kIOMapInhibitCache);
    if (!fI2cMap) {
        LOG("failed to map I2C MMIO phys=0x%llx", fI2cPhysAddr);
        unmapI2cMmio();
        return false;
    }
    fI2cBase = reinterpret_cast<volatile uint32_t *>(fI2cMap->getVirtualAddress());
    if (!fI2cBase) {
        unmapI2cMmio();
        return false;
    }

    uint32_t compType  = dwRead(DW_IC_COMP_TYPE);
    uint32_t compParam = dwRead(DW_IC_COMP_PARAM_1);
    uint32_t con       = dwRead(DW_IC_CON);
    if (compType == 0xFFFFFFFFU || compType == 0U) {
        LOG("invalid DesignWare I2C COMP_TYPE=0x%08x at phys=0x%llx", compType, fI2cPhysAddr);
        unmapI2cMmio();
        return false;
    }
    if (compType != DW_IC_COMP_TYPE_MAGIC) {
        LOG("unexpected DesignWare I2C COMP_TYPE=0x%08x (expected 0x%08x), proceeding carefully",
            compType, DW_IC_COMP_TYPE_MAGIC);
    }

    uint32_t rxDepth = ((compParam >> 8) & 0xFFU) + 1U;
    uint32_t txDepth = ((compParam >> 16) & 0xFFU) + 1U;
    fRxFifoDepth = (rxDepth >= 4U && rxDepth <= 256U) ? rxDepth : 16U;
    fTxFifoDepth = (txDepth >= 4U && txDepth <= 256U) ? txDepth : 16U;

    LOG("I2C MMIO phys=0x%llx comp=0x%08x con=0x%08x txFifo=%u rxFifo=%u",
        fI2cPhysAddr, compType, con, fTxFifoDepth, fRxFifoDepth);

    dwToggleEnable(false);
    dwWrite(DW_IC_INTR_MASK, 0U);
    (void)dwRead(DW_IC_CLR_INTR);
    if ((dwRead(DW_IC_CON) & 0x7FU) != DW_IC_CON_MASTER_FAST) {
        dwProgramTimings();
    }
    return true;
}

void GA402XVCS35L41::unmapI2cMmio() {
    fI2cBase = nullptr;
    if (fI2cMap) {
        fI2cMap->release();
        fI2cMap = nullptr;
    }
    if (fI2cDesc) {
        fI2cDesc->release();
        fI2cDesc = nullptr;
    }
}

IOReturn GA402XVCS35L41::dwTransfer(
    uint8_t addr, const uint8_t *tx, uint16_t txLen, uint8_t *rx, uint16_t rxLen) {
    if (!fI2cBase) {
        return kIOReturnNotReady;
    }
    if ((txLen > 0 && !tx) || (rxLen > 0 && !rx) || (txLen == 0 && rxLen == 0)) {
        return kIOReturnBadArgument;
    }

    if ((dwRead(DW_IC_ENABLE_STATUS) & 1U) != 0U) {
        for (int w = 0; w < 2000; w++) {
            if ((dwRead(DW_IC_STATUS) & DW_IC_STATUS_MST_ACTIVITY) == 0U) {
                break;
            }
            IODelay(5);
        }
    }

    if (dwToggleEnable(false) != kIOReturnSuccess) {
        return kIOReturnTimeout;
    }

    if ((dwRead(DW_IC_CON) & 0x7FU) != DW_IC_CON_MASTER_FAST) {
        dwProgramTimings();
    }

    dwWrite(DW_IC_INTR_MASK, 0U);
    dwWrite(DW_IC_TAR, static_cast<uint32_t>(addr) & 0x7FU);
    (void)dwRead(DW_IC_CLR_INTR);

    if (dwToggleEnable(true) != kIOReturnSuccess) {
        return kIOReturnTimeout;
    }

    // TX phase
    for (uint16_t i = 0; i < txLen; i++) {
        bool sent = false;
        for (uint32_t w = 0; w < 20000U; w++) {
            if (dwRead(DW_IC_RAW_INTR_STAT) & DW_IC_INTR_TX_ABRT) {
                (void)dwRead(DW_IC_TX_ABRT_SOURCE);
                (void)dwRead(DW_IC_CLR_TX_ABRT);
                dwToggleEnable(false);
                return kIOReturnNotResponding;
            }
            if (dwRead(DW_IC_STATUS) & DW_IC_STATUS_TFNF) {
                uint32_t cmd = static_cast<uint32_t>(tx[i]);
                if (rxLen == 0U && (i + 1U) == txLen) {
                    cmd |= DW_IC_DATA_CMD_STOP;
                }
                dwWrite(DW_IC_DATA_CMD, cmd);
                sent = true;
                break;
            }
            IODelay(5);
        }
        if (!sent) {
            dwToggleEnable(false);
            return kIOReturnTimeout;
        }
    }

    // RX phase
    if (rxLen > 0U) {
        uint32_t maxInFlight = (fRxFifoDepth > 2U) ? (fRxFifoDepth - 2U) : 1U;
        if (fTxFifoDepth > 1U && maxInFlight > (fTxFifoDepth - 1U)) {
            maxInFlight = fTxFifoDepth - 1U;
        }
        uint16_t issued = 0;
        uint16_t received = 0;
        uint32_t idleLoops = 0;

        while (received < rxLen) {
            if (dwRead(DW_IC_RAW_INTR_STAT) & DW_IC_INTR_TX_ABRT) {
                (void)dwRead(DW_IC_TX_ABRT_SOURCE);
                (void)dwRead(DW_IC_CLR_TX_ABRT);
                dwToggleEnable(false);
                return kIOReturnNotResponding;
            }

            bool progress = false;
            while (received < rxLen && (dwRead(DW_IC_STATUS) & DW_IC_STATUS_RFNE)) {
                rx[received++] = static_cast<uint8_t>(dwRead(DW_IC_DATA_CMD) & 0xFFU);
                progress = true;
            }

            while (issued < rxLen &&
                   static_cast<uint32_t>(issued - received) < maxInFlight &&
                   (dwRead(DW_IC_STATUS) & DW_IC_STATUS_TFNF)) {
                uint32_t cmd = DW_IC_DATA_CMD_READ;
                if (issued == 0U && txLen > 0U) {
                    cmd |= DW_IC_DATA_CMD_RESTART;
                }
                if ((issued + 1U) == rxLen) {
                    cmd |= DW_IC_DATA_CMD_STOP;
                }
                dwWrite(DW_IC_DATA_CMD, cmd);
                issued++;
                progress = true;
            }

            if (progress) {
                idleLoops = 0;
            } else {
                if (++idleLoops >= 20000U) {
                    dwToggleEnable(false);
                    return kIOReturnTimeout;
                }
                IODelay(5);
            }
        }
    }

    // Wait for TX FIFO empty and master idle, or TX abort
    bool done = false;
    for (uint32_t w = 0; w < 20000U; w++) {
        if (dwRead(DW_IC_RAW_INTR_STAT) & DW_IC_INTR_TX_ABRT) {
            break;
        }
        if ((dwRead(DW_IC_STATUS) & (DW_IC_STATUS_TFE | DW_IC_STATUS_MST_ACTIVITY)) ==
            DW_IC_STATUS_TFE) {
            done = true;
            break;
        }
        IODelay(5);
    }

    if (dwRead(DW_IC_RAW_INTR_STAT) & DW_IC_INTR_TX_ABRT) {
        (void)dwRead(DW_IC_TX_ABRT_SOURCE);
        (void)dwRead(DW_IC_CLR_TX_ABRT);
        dwToggleEnable(false);
        return kIOReturnNotResponding;
    }

    dwToggleEnable(false);
    return done ? kIOReturnSuccess : kIOReturnTimeout;
}

IOReturn GA402XVCS35L41::i2cWriteRaw(uint8_t addr, const uint8_t *buf, uint16_t len) {
    if (!fI2cBase || !buf || len == 0) {
        return kIOReturnBadArgument;
    }
    IOReturn ret = kIOReturnError;
    for (int attempt = 0; attempt < 3; attempt++) {
        ret = dwTransfer(addr, buf, len, nullptr, 0);
        if (ret != kIOReturnTimeout && ret != kIOReturnNotResponding) {
            break;
        }
        IOSleep(1);
    }
    return ret;
}

IOReturn GA402XVCS35L41::i2cWriteReadRaw(
    uint8_t addr, const uint8_t *tx, uint16_t txLen, uint8_t *rx, uint16_t rxLen) {
    if (!fI2cBase || !tx || !rx || txLen == 0 || rxLen == 0) {
        return kIOReturnBadArgument;
    }
    IOReturn ret = kIOReturnError;
    for (int attempt = 0; attempt < 3; attempt++) {
        ret = dwTransfer(addr, tx, txLen, rx, rxLen);
        if (ret != kIOReturnTimeout && ret != kIOReturnNotResponding) {
            break;
        }
        IOSleep(1);
    }
    return ret;
}

IOReturn GA402XVCS35L41::readReg32(uint8_t addr, uint32_t reg, uint32_t *valOut) {
    uint8_t tx[4];
    uint8_t rx[4] = {};
    writeBE32(tx, reg);
    IOReturn ret = i2cWriteReadRaw(addr, tx, 4, rx, 4);
    if (ret == kIOReturnSuccess && valOut) {
        *valOut = readBE32(rx);
    }
    return ret;
}

IOReturn GA402XVCS35L41::writeReg32(uint8_t addr, uint32_t reg, uint32_t val) {
    uint8_t tx[8];
    writeBE32(&tx[0], reg);
    writeBE32(&tx[4], val);
    return i2cWriteRaw(addr, tx, 8);
}

IOReturn GA402XVCS35L41::updateReg32(uint8_t addr, uint32_t reg, uint32_t mask, uint32_t val) {
    uint32_t cur = 0;
    IOReturn ret = readReg32(addr, reg, &cur);
    if (ret != kIOReturnSuccess) {
        return ret;
    }
    uint32_t next = (cur & ~mask) | (val & mask);
    return writeReg32(addr, reg, next);
}

IOReturn GA402XVCS35L41::writeRegSeq(uint8_t addr, const CS35L41RegVal *seq, size_t count) {
    for (size_t i = 0; i < count; i++) {
        IOReturn ret = writeReg32(addr, seq[i].reg, seq[i].val);
        if (ret != kIOReturnSuccess) {
            return ret;
        }
    }
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::bulkWriteDsp(uint8_t addr, uint32_t baseReg, const uint8_t *data, size_t len) {
    if (!data || (len % 4U) != 0U) {
        return kIOReturnBadArgument;
    }
    uint8_t pkt[4 + kI2cChunkBytes];
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > kI2cChunkBytes) {
            chunk = kI2cChunkBytes;
        }
        writeBE32(pkt, baseReg + static_cast<uint32_t>(off));
        memcpy(pkt + 4, data + off, chunk);
        IOReturn ret = i2cWriteRaw(addr, pkt, static_cast<uint16_t>(4 + chunk));
        if (ret != kIOReturnSuccess) {
            return ret;
        }
        off += chunk;
    }
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::readUnpack32(uint8_t addr, uint32_t baseReg, uint32_t *outWords, size_t count) {
    for (size_t i = 0; i < count; i++) {
        IOReturn ret = readReg32(addr, baseReg + static_cast<uint32_t>(i * 4U), &outWords[i]);
        if (ret != kIOReturnSuccess) {
            return ret;
        }
    }
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::waitBootDone(uint8_t addr) {
    uint32_t st4 = 0;
    IOReturn ret = kIOReturnTimeout;
    for (int i = 0; i < 100; i++) {
        ret = readReg32(addr, CS35L41_IRQ1_STATUS4, &st4);
        if (ret == kIOReturnSuccess && (st4 & CS35L41_OTP_BOOT_DONE)) {
            uint32_t st3 = 0;
            ret = readReg32(addr, CS35L41_IRQ1_STATUS3, &st3);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            if (st3 & CS35L41_OTP_BOOT_ERR) {
                LOG("addr 0x%02x OTP_BOOT_ERR status3=0x%08x", addr, st3);
                return kIOReturnIOError;
            }
            return kIOReturnSuccess;
        }
        IOSleep(1);
    }
    LOG("addr 0x%02x OTP_BOOT_DONE timeout (last st4=0x%08x ret=0x%x)", addr, st4, ret);
    return kIOReturnTimeout;
}

IOReturn GA402XVCS35L41::unlockTestKey(uint8_t addr) {
    IOReturn ret = writeReg32(addr, CS35L41_TEST_KEY_CTL, 0x00000055U);
    if (ret != kIOReturnSuccess) return ret;
    return writeReg32(addr, CS35L41_TEST_KEY_CTL, 0x000000AAU);
}

IOReturn GA402XVCS35L41::lockTestKey(uint8_t addr) {
    IOReturn ret = writeReg32(addr, CS35L41_TEST_KEY_CTL, 0x000000CCU);
    if (ret != kIOReturnSuccess) return ret;
    return writeReg32(addr, CS35L41_TEST_KEY_CTL, 0x00000033U);
}

IOReturn GA402XVCS35L41::unpackOtp(uint8_t addr) {
    uint32_t otpId = 0;
    IOReturn ret = readReg32(addr, CS35L41_OTPID, &otpId);
    if (ret != kIOReturnSuccess) {
        return ret;
    }

    const CS35L41OtpElem *map = nullptr;
    size_t mapLen = 0;
    if (otpId == 0x01U || otpId == 0x08U) {
        map = kCS35L41OtpMap1;
        mapLen = sizeof(kCS35L41OtpMap1) / sizeof(kCS35L41OtpMap1[0]);
    } else if (otpId == 0x02U || otpId == 0x03U || otpId == 0x06U) {
        map = kCS35L41OtpMap2;
        mapLen = sizeof(kCS35L41OtpMap2) / sizeof(kCS35L41OtpMap2[0]);
    } else {
        LOG("addr 0x%02x unknown OTP_ID=0x%08x, skipping OTP unpack", addr, otpId);
        return kIOReturnSuccess;
    }

    uint32_t otpMem[CS35L41_OTP_SIZE_WORDS] = {};
    ret = readUnpack32(addr, CS35L41_OTP_MEM0, otpMem, CS35L41_OTP_SIZE_WORDS);
    if (ret != kIOReturnSuccess) {
        return ret;
    }

    uint32_t bitOffset = 16;
    uint32_t wordOffset = 2;
    for (size_t i = 0; i < mapLen; i++) {
        uint8_t size = map[i].size;
        if (size == 0 || size > 31 || wordOffset >= CS35L41_OTP_SIZE_WORDS) {
            break;
        }
        uint32_t otpVal = 0;
        if (bitOffset + size > 32U) {
            if (wordOffset + 1U >= CS35L41_OTP_SIZE_WORDS) {
                break;
            }
            uint32_t lowBits = 32U - bitOffset;
            uint32_t hiBits = size - lowBits;
            uint32_t lo = otpMem[wordOffset] >> bitOffset;
            uint32_t hi = (otpMem[++wordOffset] & ((1U << hiBits) - 1U)) << lowBits;
            otpVal = lo | hi;
            bitOffset = hiBits;
        } else {
            otpVal = static_cast<uint32_t>((otpMem[wordOffset] >> bitOffset) & ((1ULL << size) - 1ULL));
            bitOffset += size;
            if (bitOffset == 32U) {
                bitOffset = 0;
                wordOffset++;
            }
        }

        if (map[i].reg != 0U) {
            uint32_t mask = static_cast<uint32_t>(((1ULL << size) - 1ULL) << map[i].shift);
            ret = updateReg32(addr, map[i].reg, mask, otpVal << map[i].shift);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
        }
    }
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::configBoost(GA402XVAmpContext *amp) {
    uint8_t lbstVal = 0;
    switch (amp->bstIndNh) {
    case 1000: lbstVal = 0; break;
    case 1200: lbstVal = 1; break;
    case 1500: lbstVal = 2; break;
    case 2200: lbstVal = 3; break;
    default:   lbstVal = 0; break;
    }

    uint8_t capRange = 1; // 24 uF default
    if (amp->bstCapUf <= 19)       capRange = 0;
    else if (amp->bstCapUf <= 50)  capRange = 1;
    else if (amp->bstCapUf <= 100) capRange = 2;
    else if (amp->bstCapUf <= 200) capRange = 3;
    else                           capRange = 4;

    int32_t ipk = amp->bstIpkMa;
    if (ipk < 1600) ipk = 1600;
    if (ipk > 4500) ipk = 4500;
    uint32_t ipkScaled = static_cast<uint32_t>(((ipk - 1600) / 50) + 0x10);

    uint32_t coeffVal = static_cast<uint32_t>(kCS35L41BstK1[lbstVal][capRange]) |
                        (static_cast<uint32_t>(kCS35L41BstK2[lbstVal][capRange]) << 8);
    IOReturn ret = updateReg32(amp->i2cAddr, CS35L41_BSTCVRT_COEFF, 0x0000FFFFU, coeffVal);
    if (ret != kIOReturnSuccess) return ret;

    uint32_t slopeVal = (static_cast<uint32_t>(kCS35L41BstSlope[lbstVal]) << 8) | lbstVal;
    ret = updateReg32(amp->i2cAddr, CS35L41_BSTCVRT_SLOPE_LBST, 0x0000FF03U, slopeVal);
    if (ret != kIOReturnSuccess) return ret;

    ret = updateReg32(amp->i2cAddr, CS35L41_BSTCVRT_PEAK_CUR, 0x0000007FU, ipkScaled);
    if (ret != kIOReturnSuccess) return ret;

    return updateReg32(amp->i2cAddr, CS35L41_PWR_CTRL2,
                       CS35L41_BST_EN_MASK,
                       CS35L41_BST_EN_DEFAULT << CS35L41_BST_EN_SHIFT);
}

IOReturn GA402XVCS35L41::configGpioPads(GA402XVAmpContext *amp) {
    // Configure GPIO1/GPIO2 direction & function (GPIO1 HiZ, GPIO2 INT Open-Drain)
    IOReturn ret = updateReg32(amp->i2cAddr, CS35L41_GPIO1_CTRL1, 0x80001000U, 0x80000000U);
    if (ret != kIOReturnSuccess) return ret;

    ret = updateReg32(amp->i2cAddr, CS35L41_GPIO2_CTRL1, 0x80001000U, 0x80000000U);
    if (ret != kIOReturnSuccess) return ret;

    ret = updateReg32(amp->i2cAddr, CS35L41_GPIO_PAD_CONTROL,
                      0x00030000U, (amp->gpio1Func << 16) & 0x00030000U);
    if (ret != kIOReturnSuccess) return ret;

    return updateReg32(amp->i2cAddr, CS35L41_GPIO_PAD_CONTROL,
                       0x07000000U, (amp->gpio2Func << 24) & 0x07000000U);
}

IOReturn GA402XVCS35L41::configIrqAndSlots(uint8_t idx, GA402XVAmpContext *amp) {
    // Clear latched IRQ flags & unmask critical protection/PLL/boot bits
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_STATUS1, 0xFFFFFFFFU);
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_STATUS2, 0xFFFFFFFFU);
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_STATUS3, 0xFFFFFFFFU);
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_STATUS4, 0xFFFFFFFFU);

    // Clear bits for BST_OVP(6), BST_DCM_UVP(7), BST_SHORT(8), TEMP_WARN(15), TEMP_ERR(17), AMP_SHORT(31)
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_MASK1, ~0x800281C0U);
    writeReg32(amp->i2cAddr, CS35L41_IRQ1_MASK3, 0x7FFDFE3FU);

    // Channel TX & RX slot mapping (Amp 0 Left rx_slot=0, Amp 1 Right rx_slot=1)
    uint32_t txSlots = (idx == 0) ? 0x06040200U : 0x07050301U;
    IOReturn ret = writeReg32(amp->i2cAddr, CS35L41_SP_FRAME_TX_SLOT, txSlots);
    if (ret != kIOReturnSuccess) return ret;

    return writeReg32(amp->i2cAddr, CS35L41_SP_FRAME_RX_SLOT, amp->spkPos & 0x3FU);
}

IOReturn GA402XVCS35L41::sendCsplMbox(uint8_t addr, uint32_t cmd, uint32_t expectedSts) {
    IOReturn ret = writeReg32(addr, CS35L41_DSP_VIRT1_MBOX_1, cmd);
    if (ret != kIOReturnSuccess) {
        return ret;
    }
    uint32_t sts = 0;
    for (int i = 0; i < 10; i++) {
        IOSleep(1);
        ret = readReg32(addr, CS35L41_DSP_MBOX_2, &sts);
        if (ret == kIOReturnSuccess && sts == expectedSts) {
            return kIOReturnSuccess;
        }
    }
    LOG("addr 0x%02x mbox cmd=%u timed out (sts=%u expected=%u)", addr, cmd, sts, expectedSts);
    return kIOReturnTimeout;
}

IOReturn GA402XVCS35L41::loadHaloDsp(uint8_t idx, GA402XVAmpContext *amp) {
    const uint8_t addr = amp->i2cAddr;
    const size_t wmfwLen = sizeof(kCS35L41WmfwData);
    if (wmfwLen < 16U) {
        return kIOReturnBadArgument;
    }

    // 1. Parse & upload WMFW blocks verbatim into Halo PM/XM/YM packed memories
    const uint32_t hdrLen = readLE32(&kCS35L41WmfwData[4]);
    size_t pos = hdrLen;
    while (pos + 8U <= wmfwLen) {
        const uint32_t offType = readLE32(&kCS35L41WmfwData[pos]);
        const uint32_t blkLen  = readLE32(&kCS35L41WmfwData[pos + 4]);
        const uint8_t blkType  = static_cast<uint8_t>((offType >> 24) & 0xFFU);
        const uint32_t blkOff  = offType & 0x00FFFFFFU;
        if (pos + 8U + blkLen > wmfwLen) {
            return kIOReturnUnderrun;
        }
        const uint8_t *payload = &kCS35L41WmfwData[pos + 8];
        uint32_t dstReg = 0;
        switch (blkType) {
        case 0x10U: // WMFW_HALO_PM_PACKED
            dstReg = CS35L41_DSP1_PMEM_0 + (blkOff * 5U);
            break;
        case 0x11U: // WMFW_HALO_XM_PACKED
            dstReg = CS35L41_DSP1_XMEM_PACK_0 + ((blkOff * 3U) & ~0x3U);
            break;
        case 0x12U: // WMFW_HALO_YM_PACKED
            dstReg = CS35L41_DSP1_YMEM_PACK_0 + ((blkOff * 3U) & ~0x3U);
            break;
        default:
            dstReg = 0;
            break;
        }
        if (dstReg != 0U && blkLen > 0U) {
            IOReturn ret = bulkWriteDsp(addr, dstReg, payload, blkLen);
            if (ret != kIOReturnSuccess) {
                LOG("addr 0x%02x WMFW block type=0x%02x reg=0x%08x write failed: 0x%x",
                    addr, blkType, dstReg, ret);
                return ret;
            }
        }
        pos += 8U + blkLen;
    }

    // 2. Read Halo ID + Algorithm Table live from CS35L41_DSP1_XMEM_UNPACK24_0
    uint32_t idHdr[10] = {};
    IOReturn ret = readUnpack32(addr, CS35L41_DSP1_XMEM_UNPACK24_0, idHdr, 10);
    if (ret != kIOReturnSuccess) {
        return ret;
    }
    amp->fwXmBase = idHdr[5];
    uint32_t nAlgs = idHdr[9];
    if (nAlgs == 0U || nAlgs > 16U) {
        LOG("addr 0x%02x unexpected Halo n_algs=%u", addr, nAlgs);
        return kIOReturnInvalid;
    }

    // 6 words per alg + 1 terminator (0x00bedead), max 16*6+1 = 97 words
    uint32_t algWords[97] = {};
    const size_t nRead = (nAlgs * 6U) + 1U;
    ret = readUnpack32(addr, CS35L41_DSP1_XMEM_UNPACK24_0 + (10U * 4U), algWords, nRead);
    if (ret != kIOReturnSuccess) {
        return ret;
    }
    if (algWords[nAlgs * 6U] != 0x00BEDEADU) {
        LOG("addr 0x%02x Halo alg terminator mismatch: 0x%08x", addr, algWords[nAlgs * 6U]);
        return kIOReturnInvalid;
    }

    amp->csplXmBase = 0;
    amp->csplYmBase = 0;
    for (uint32_t i = 0; i < nAlgs; i++) {
        uint32_t algId = algWords[i * 6U + 0U];
        if (algId == 0x000000CDU) {
            amp->csplXmBase = algWords[i * 6U + 2U];
            amp->csplYmBase = algWords[i * 6U + 4U];
            break;
        }
    }
    if (amp->csplYmBase == 0U) {
        LOG("addr 0x%02x CSPL algorithm base not found in Halo table", addr);
        return kIOReturnNotFound;
    }

    // 3. Upload matching GA402XV WMDR tuning binary (spkid V0/V1 x Amp A0/A1)
    const uint8_t *tunData = nullptr;
    size_t tunLen = 0;
    if (fSpkidVal == 1) {
        tunData = (idx == 0) ? kCS35L41TuningV1_A0 : kCS35L41TuningV1_A1;
        tunLen  = (idx == 0) ? sizeof(kCS35L41TuningV1_A0) : sizeof(kCS35L41TuningV1_A1);
    } else {
        tunData = (idx == 0) ? kCS35L41TuningV0_A0 : kCS35L41TuningV0_A1;
        tunLen  = (idx == 0) ? sizeof(kCS35L41TuningV0_A0) : sizeof(kCS35L41TuningV0_A1);
    }

    const uint32_t wmdrHdrLen = readLE32(&tunData[4]);
    size_t tpos = wmdrHdrLen;
    while (tpos + 20U <= tunLen) {
        uint16_t itemOff  = readLE16(&tunData[tpos]);
        uint16_t itemType = readLE16(&tunData[tpos + 2]);
        uint32_t itemId   = readLE32(&tunData[tpos + 4]);
        uint32_t itemLen  = readLE32(&tunData[tpos + 16]);
        if (tpos + 20U + itemLen > tunLen) {
            return kIOReturnUnderrun;
        }
        const uint8_t *itemData = &tunData[tpos + 20];
        if (itemId == 0x000000CDU) {
            uint32_t reg = 0;
            if (itemType == 0x0012U) {
                reg = ((CS35L41_DSP1_YMEM_PACK_0 + (amp->csplYmBase * 3U)) & ~0x3U) + itemOff;
            } else if (itemType == 0x0011U) {
                reg = ((CS35L41_DSP1_XMEM_PACK_0 + (amp->csplXmBase * 3U)) & ~0x3U) + itemOff;
            }
            if (reg != 0U && itemLen > 0U) {
                ret = bulkWriteDsp(addr, reg, itemData, itemLen);
                if (ret != kIOReturnSuccess) {
                    LOG("addr 0x%02x tuning write failed reg=0x%08x: 0x%x", addr, reg, ret);
                    return ret;
                }
            }
        }
        tpos += 20U + ((itemLen + 3U) & ~0x3U);
    }

    // 4. Apply FS errata patch
    ret = writeRegSeq(addr, kCS35L41FsErrata,
                      sizeof(kCS35L41FsErrata) / sizeof(kCS35L41FsErrata[0]));
    if (ret != kIOReturnSuccess) {
        return ret;
    }

    // 5. Unlock, configure, and lock Halo MPU banks
    writeReg32(addr, CS35L41_DSP1_MPU_LOCK_CONFIG, 0x5555U);
    writeReg32(addr, CS35L41_DSP1_MPU_LOCK_CONFIG, 0xAAAAU);
    for (uint32_t bank = 0; bank < 4; bank++) {
        uint32_t b = CS35L41_DSP1_MPU_XMEM_ACCESS_0 + (bank * 0x18U);
        writeReg32(addr, b + 0x00U, 0xFFFFFFFFU); // XMEM_ACCESS
        writeReg32(addr, b + 0x04U, 0xFFFFFFFFU); // YMEM_ACCESS
        writeReg32(addr, b + 0x08U, 0xFFFFFFFFU); // WINDOW_ACCESS
        writeReg32(addr, b + 0x0CU, 0xFFFFFFFFU); // XREG_ACCESS
        writeReg32(addr, b + 0x14U, 0xFFFFFFFFU); // YREG_ACCESS
    }
    writeReg32(addr, CS35L41_DSP1_MPU_LOCK_CONFIG, 0U);

    // 6. Start Halo DSP Core (set RESET|EN, then clear RESET)
    ret = updateReg32(addr, CS35L41_DSP1_CCM_CORE_CTRL,
                      CS35L41_HALO_CORE_RESET | CS35L41_HALO_CORE_EN,
                      CS35L41_HALO_CORE_RESET | CS35L41_HALO_CORE_EN);
    if (ret != kIOReturnSuccess) return ret;
    ret = updateReg32(addr, CS35L41_DSP1_CCM_CORE_CTRL, CS35L41_HALO_CORE_RESET, 0U);
    if (ret != kIOReturnSuccess) return ret;

    // 7. Poll HALO_STATE == 2 (RUN)
    const uint32_t haloStateReg =
        CS35L41_DSP1_XMEM_UNPACK24_0 + ((amp->fwXmBase + CS35L41_HALO_STATE_WORD_OFF) * 4U);
    uint32_t haloSts = 0;
    bool haloRunning = false;
    for (int i = 0; i < 30; i++) {
        IOSleep(1);
        if (readReg32(addr, haloStateReg, &haloSts) == kIOReturnSuccess &&
            haloSts == CS35L41_HALO_STATE_RUN) {
            haloRunning = true;
            break;
        }
    }
    if (!haloRunning) {
        LOG("addr 0x%02x HALO_STATE timeout (val=%u)", addr, haloSts);
        return kIOReturnTimeout;
    }

    // 8. Verify MBOX_2 and pause CSPL until playback begins
    uint32_t mbox2 = 0;
    ret = readReg32(addr, CS35L41_DSP_MBOX_2, &mbox2);
    if (ret != kIOReturnSuccess ||
        (mbox2 != CS35L41_MBOX_STS_RUNNING && mbox2 != CS35L41_MBOX_STS_PAUSED)) {
        LOG("addr 0x%02x invalid DSP MBOX2=%u", addr, mbox2);
        return kIOReturnInvalid;
    }

    return sendCsplMbox(addr, CS35L41_MBOX_CMD_PAUSE, CS35L41_MBOX_STS_PAUSED);
}

bool GA402XVCS35L41::initSingleAmpLocked(uint8_t idx) {
    GA402XVAmpContext *amp = &fAmps[idx];
    const uint8_t addr = amp->i2cAddr;
    amp->present = false;
    amp->dspRunning = false;
    amp->playbackActive = false;
    amp->lastErr = 0;
    amp->initStage = kGA402XVStageUninit;

    // Issue software reset & wait OTP boot done
    writeReg32(addr, CS35L41_SFT_RESET, CS35L41_SOFTWARE_RESET);
    IOSleep(3);

    IOReturn ret = waitBootDone(addr);
    if (ret != kIOReturnSuccess) {
        amp->initStage = kGA402XVStageBootWaitFail;
        amp->lastErr = ret;
        return false;
    }

    // Read & validate chip IDs
    ret = readReg32(addr, CS35L41_DEVID, &amp->devId);
    if (ret != kIOReturnSuccess) {
        amp->initStage = kGA402XVStageIdMismatch;
        amp->lastErr = ret;
        return false;
    }
    readReg32(addr, CS35L41_REVID, &amp->revId);
    readReg32(addr, CS35L41_RELID, &amp->relId);
    readReg32(addr, CS35L41_OTPID, &amp->otpId);

    uint32_t mtlRev = amp->revId & CS35L41_MTLREVID_MASK;
    uint32_t expectedId = (mtlRev % 2U) ? CS35L41R_CHIP_ID : CS35L41_CHIP_ID;
    if (amp->devId != expectedId && amp->devId != CS35L41_CHIP_ID) {
        LOG("addr 0x%02x unexpected DEVID=0x%08x REVID=0x%08x", addr, amp->devId, amp->revId);
        amp->initStage = kGA402XVStageIdMismatch;
        amp->lastErr = kIOReturnDeviceError;
        return false;
    }
    amp->present = true;

    // Unlock test key -> Rev B2 errata -> OTP unpack -> Lock test key
    ret = unlockTestKey(addr);
    if (ret == kIOReturnSuccess) {
        ret = writeRegSeq(addr, kCS35L41RevB2Errata,
                          sizeof(kCS35L41RevB2Errata) / sizeof(kCS35L41RevB2Errata[0]));
        if (ret == kIOReturnSuccess) {
            ret = writeReg32(addr, CS35L41_DSP1_CCM_CORE_CTRL, 0U);
        }
        if (ret == kIOReturnSuccess) {
            ret = unpackOtp(addr);
        }
        lockTestKey(addr);
    }
    if (ret != kIOReturnSuccess) {
        amp->initStage = kGA402XVStageErrataFail;
        amp->lastErr = ret;
        return false;
    }

    // Internal boost, GPIO pads, IRQ masks, TDM/I2S slot map
    ret = configBoost(amp);
    if (ret == kIOReturnSuccess) ret = configGpioPads(amp);
    if (ret == kIOReturnSuccess) ret = configIrqAndSlots(idx, amp);
    if (ret != kIOReturnSuccess) {
        amp->initStage = kGA402XVStageErrataFail;
        amp->lastErr = ret;
        return false;
    }

    // Load Halo DSP firmware + GA402XV tuning
    ret = loadHaloDsp(idx, amp);
    if (ret == kIOReturnSuccess) {
        amp->dspRunning = true;
        amp->initStage = kGA402XVStageReadyDsp;
        writeRegSeq(addr, kCS35L41ConfigDsp,
                    sizeof(kCS35L41ConfigDsp) / sizeof(kCS35L41ConfigDsp[0]));
    } else {
        LOG("addr 0x%02x DSP load failed (0x%x), falling back to bypass mode", addr, ret);
        amp->dspRunning = false;
        amp->lastErr = ret;
        amp->initStage = kGA402XVStageReadyBypass;
        writeRegSeq(addr, kCS35L41ConfigBypass,
                    sizeof(kCS35L41ConfigBypass) / sizeof(kCS35L41ConfigBypass[0]));
    }

    // Keep slot mapping authoritative and start muted until audio stream opens
    writeReg32(addr, CS35L41_SP_FRAME_TX_SLOT, (idx == 0) ? 0x06040200U : 0x07050301U);
    writeReg32(addr, CS35L41_SP_FRAME_RX_SLOT, amp->spkPos & 0x3FU);
    writeReg32(addr, CS35L41_AMP_GAIN_CTRL, 0U);
    writeReg32(addr, CS35L41_AMP_DIG_VOL_CTRL, 0x0000A678U);
    return true;
}

void GA402XVCS35L41::initializeAllLocked() {
    fActivePlayback = false;
    fIdleTicks = 0;

    // Pulse hardware reset GPIO (if mapped and present in _CRS) and sample spkid
    pulseResetGpio();
    fSpkidVal = readSpkidGpio();

    for (uint8_t i = 0; i < fNumAmps; i++) {
        initSingleAmpLocked(i);
    }
}

void GA402XVCS35L41::startPlaybackLocked() {
    if (fActivePlayback) {
        return;
    }
    for (uint8_t i = 0; i < fNumAmps; i++) {
        GA402XVAmpContext *amp = &fAmps[i];
        if (!amp->present) {
            continue;
        }
        const uint8_t addr = amp->i2cAddr;
        const uint32_t txSlot = (i == 0) ? 0x06040200U : 0x07050301U;

        if (amp->dspRunning) {
            writeRegSeq(addr, kCS35L41ConfigDsp,
                        sizeof(kCS35L41ConfigDsp) / sizeof(kCS35L41ConfigDsp[0]));
            updateReg32(addr, CS35L41_PWR_CTRL2,
                        CS35L41_VMON_EN_MASK | CS35L41_IMON_EN_MASK,
                        CS35L41_VMON_EN_MASK | CS35L41_IMON_EN_MASK);
            sendCsplMbox(addr, CS35L41_MBOX_CMD_RESUME, CS35L41_MBOX_STS_RUNNING);
        } else {
            writeRegSeq(addr, kCS35L41ConfigBypass,
                        sizeof(kCS35L41ConfigBypass) / sizeof(kCS35L41ConfigBypass[0]));
        }

        writeReg32(addr, CS35L41_SP_FRAME_TX_SLOT, txSlot);
        writeReg32(addr, CS35L41_SP_FRAME_RX_SLOT, amp->spkPos & 0x3FU);

        updateReg32(addr, CS35L41_PWR_CTRL2, CS35L41_AMP_EN_MASK, CS35L41_AMP_EN_MASK);

        // Clear any stale fault/PLL latches before asserting GLOBAL_EN
        uint32_t errs = 0;
        if (readReg32(addr, CS35L41_IRQ1_STATUS1, &errs) == kIOReturnSuccess && errs != 0U) {
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, 0U);
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, errs);
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, 0U);
            writeReg32(addr, CS35L41_IRQ1_STATUS1, errs);
        }
        writeReg32(addr, CS35L41_IRQ1_STATUS3, 0xFFFFFFFFU);

        // Allow up to 50 ms for I2S BCLK/PLL to settle (e.g. AppleALC AmpPreDelay)
        for (int c = 0; c < 25; c++) {
            uint32_t raw3 = 0;
            uint32_t clkDet = 0;
            if (readReg32(addr, CS35L41_IRQ1_RAW_STATUS3, &raw3) == kIOReturnSuccess &&
                readReg32(addr, CS35L41_CLOCK_DETECT_1, &clkDet) == kIOReturnSuccess) {
                if ((raw3 & CS35L41_PLL_LOCK_BIT) != 0U || clkDet != 0U) {
                    break;
                }
            }
            IOSleep(2);
        }

        writeReg32(addr, CS35L41_IRQ1_STATUS1, CS35L41_PUP_DONE_MASK);
        updateReg32(addr, CS35L41_PWR_CTRL1, CS35L41_GLOBAL_EN_MASK, CS35L41_GLOBAL_EN_MASK);

        uint32_t st1 = 0;
        for (int p = 0; p < 100; p++) {
            if (readReg32(addr, CS35L41_IRQ1_STATUS1, &st1) == kIOReturnSuccess &&
                (st1 & CS35L41_PUP_DONE_MASK)) {
                writeReg32(addr, CS35L41_IRQ1_STATUS1, CS35L41_PUP_DONE_MASK);
                break;
            }
            IOSleep(1);
        }

        // Unmute with calibrated OEM gain (+17.5 dB for DSP, +4.5 dB for bypass)
        writeReg32(addr, CS35L41_AMP_DIG_VOL_CTRL, 0x00008000U);
        uint32_t gainReg = amp->dspRunning
                               ? ((CS35L41_DEFAULT_GAIN_PCM << 5) | CS35L41_DEFAULT_GAIN_PDM)
                               : CS35L41_SAFE_BYPASS_GAIN_REG;
        writeReg32(addr, CS35L41_AMP_GAIN_CTRL, gainReg);
        amp->playbackActive = true;
    }
    fActivePlayback = true;
}

void GA402XVCS35L41::stopPlaybackLocked() {
    if (!fActivePlayback) {
        return;
    }
    for (uint8_t i = 0; i < fNumAmps; i++) {
        GA402XVAmpContext *amp = &fAmps[i];
        if (!amp->present) {
            continue;
        }
        const uint8_t addr = amp->i2cAddr;

        writeReg32(addr, CS35L41_AMP_GAIN_CTRL, 0U);
        writeReg32(addr, CS35L41_AMP_DIG_VOL_CTRL, 0x0000A678U);

        writeReg32(addr, CS35L41_IRQ1_STATUS1, CS35L41_PDN_DONE_MASK);
        updateReg32(addr, CS35L41_PWR_CTRL1, CS35L41_GLOBAL_EN_MASK, 0U);

        uint32_t st1 = 0;
        for (int p = 0; p < 100; p++) {
            if (readReg32(addr, CS35L41_IRQ1_STATUS1, &st1) == kIOReturnSuccess &&
                (st1 & CS35L41_PDN_DONE_MASK)) {
                writeReg32(addr, CS35L41_IRQ1_STATUS1, CS35L41_PDN_DONE_MASK);
                break;
            }
            IOSleep(1);
        }

        updateReg32(addr, CS35L41_PWR_CTRL2, CS35L41_AMP_EN_MASK, 0U);
        if (amp->dspRunning) {
            sendCsplMbox(addr, CS35L41_MBOX_CMD_PAUSE, CS35L41_MBOX_STS_PAUSED);
            updateReg32(addr, CS35L41_PWR_CTRL2,
                        CS35L41_VMON_EN_MASK | CS35L41_IMON_EN_MASK, 0U);
        }

        // Release any fault latches before next playback
        uint32_t errs = 0;
        if (readReg32(addr, CS35L41_IRQ1_STATUS1, &errs) == kIOReturnSuccess && errs != 0U) {
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, 0U);
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, errs);
            writeReg32(addr, CS35L41_PROTECT_REL_ERR_IGN, 0U);
            writeReg32(addr, CS35L41_IRQ1_STATUS1, errs);
        }
        amp->playbackActive = false;
    }
    fActivePlayback = false;
}

uint32_t GA402XVCS35L41::queryHdaOutputState() {
    uint32_t activeState = 0;
    OSDictionary *match = IOService::serviceMatching("AppleHDAEngineOutput");
    if (!match) {
        return 0;
    }
    OSIterator *iter = IOService::getMatchingServices(match);
    match->release();
    if (!iter) {
        return 0;
    }
    OSObject *obj = nullptr;
    while ((obj = iter->getNextObject()) != nullptr) {
        IOService *svc = OSDynamicCast(IOService, obj);
        if (!svc) continue;
        OSNumber *stateNum = OSDynamicCast(OSNumber, svc->getProperty("IOAudioEngineState"));
        if (stateNum && stateNum->unsigned32BitValue() != 0U) {
            activeState = stateNum->unsigned32BitValue();
            break;
        }
    }
    iter->release();
    return activeState;
}

void GA402XVCS35L41::sPollTimerFired(OSObject *owner, IOTimerEventSource *sender) {
    (void)sender;
    GA402XVCS35L41 *self = OSDynamicCast(GA402XVCS35L41, owner);
    if (self) {
        self->onPollTimer();
    }
}

void GA402XVCS35L41::onPollTimer() {
    if (fStopping || fSleeping || !fLock) {
        return;
    }
    uint32_t hdaSt = queryHdaOutputState();

    IOLockLock(fLock);
    fHdaEngineState = hdaSt;
    bool wantOn = false;
    if (fPlaybackMode == kGA402XVModeForceOn) {
        wantOn = true;
        fIdleTicks = 0;
    } else if (fPlaybackMode == kGA402XVModeForceOff) {
        wantOn = false;
        fIdleTicks = kIdleHangTicks;
    } else {
        if (hdaSt != 0U) {
            wantOn = true;
            fIdleTicks = 0;
        } else if (fActivePlayback) {
            if (fIdleTicks < kIdleHangTicks) {
                fIdleTicks++;
                wantOn = true;
            } else {
                wantOn = false;
            }
        }
    }

    if (wantOn && !fActivePlayback) {
        startPlaybackLocked();
    } else if (!wantOn && fActivePlayback) {
        stopPlaybackLocked();
    }
    IOLockUnlock(fLock);

    if (!fStopping && !fSleeping && fTimer) {
        fTimer->setTimeoutMS(kPollIntervalMs);
    }
}

void GA402XVCS35L41::publishRegistryMetadata() {
    setProperty("GA402XV_SubsysID", static_cast<uint64_t>(fSubsysId), 32);
    setProperty("GA402XV_SpkID", static_cast<uint64_t>(fSpkidVal), 32);
    setProperty("GA402XV_HasDSD", fHasDsd);
    setProperty("GA402XV_ResetPin", static_cast<uint64_t>(fResetPin), 8);
    setProperty("GA402XV_SpkIdPin", static_cast<uint64_t>(fSpkidPin), 8);

    OSArray *addrArr = OSArray::withCapacity(fNumAmps);
    OSArray *stageArr = OSArray::withCapacity(fNumAmps);
    OSArray *devidArr = OSArray::withCapacity(fNumAmps);
    OSArray *revidArr = OSArray::withCapacity(fNumAmps);
    if (addrArr && stageArr && devidArr && revidArr) {
        for (uint8_t i = 0; i < fNumAmps; i++) {
            OSNumber *n0 = OSNumber::withNumber(fAmps[i].i2cAddr, 8);
            OSNumber *n1 = OSNumber::withNumber(fAmps[i].initStage, 8);
            OSNumber *n2 = OSNumber::withNumber(fAmps[i].devId, 32);
            OSNumber *n3 = OSNumber::withNumber(fAmps[i].revId, 32);
            if (n0) { addrArr->setObject(n0); n0->release(); }
            if (n1) { stageArr->setObject(n1); n1->release(); }
            if (n2) { devidArr->setObject(n2); n2->release(); }
            if (n3) { revidArr->setObject(n3); n3->release(); }
        }
        setProperty("GA402XV_I2CAddrs", addrArr);
        setProperty("GA402XV_InitStages", stageArr);
        setProperty("GA402XV_DevIDs", devidArr);
        setProperty("GA402XV_RevIDs", revidArr);
    }
    if (addrArr) addrArr->release();
    if (stageArr) stageArr->release();
    if (devidArr) devidArr->release();
    if (revidArr) revidArr->release();

    OSArray *gpioArr = OSArray::withCapacity(fNumGpioPins);
    if (gpioArr) {
        for (uint8_t i = 0; i < fNumGpioPins; i++) {
            OSNumber *g = OSNumber::withNumber(fGpioPins[i], 16);
            if (g) { gpioArr->setObject(g); g->release(); }
        }
        setProperty("GA402XV_GpioPins", gpioArr);
        gpioArr->release();
    }
}

IOReturn GA402XVCS35L41::getStatusSnapshot(GA402XVAmpStatus *out) {
    if (!out || !fLock) {
        return kIOReturnBadArgument;
    }
    bzero(out, sizeof(*out));
    out->structVersion = 1;

    IOLockLock(fLock);
    out->subsysId = fSubsysId;
    out->numAmps = fNumAmps;
    out->numGpioPins = fNumGpioPins;
    out->resetPin = fResetPin;
    out->spkidPin = fSpkidPin;
    out->spkidVal = fSpkidVal;
    out->hdaEngineState = fHdaEngineState;
    out->playbackMode = fPlaybackMode;
    out->activePlayback = fActivePlayback ? 1U : 0U;
    out->hasDsd = fHasDsd ? 1U : 0U;
    out->gpioMapped = (fGpioBase != nullptr) ? 1U : 0U;
    for (uint8_t i = 0; i < fNumGpioPins && i < kGA402XVMaxGpioPins; i++) {
        out->gpioPins[i] = fGpioPins[i];
        out->gpioTypes[i] = fGpioTypes[i];
        out->gpioInitialReg[i] = fGpioInitReg[i];
    }
    for (uint8_t i = 0; i < fNumAmps && i < kGA402XVMaxAmps; i++) {
        GA402XVAmpContext *src = &fAmps[i];
        GA402XVAmpChipStatus *dst = &out->amps[i];
        dst->present = src->present ? 1U : 0U;
        dst->i2cAddr = src->i2cAddr;
        dst->spkPos = src->spkPos;
        dst->dspRunning = src->dspRunning ? 1U : 0U;
        dst->playbackActive = src->playbackActive ? 1U : 0U;
        dst->initStage = src->initStage;
        dst->lastErr = src->lastErr;
        dst->devId = src->devId;
        dst->revId = src->revId;
        dst->relId = src->relId;
        dst->otpId = src->otpId;
        if (src->present) {
            const uint8_t a = src->i2cAddr;
            if (src->fwXmBase != 0U) {
                readReg32(a, CS35L41_DSP1_XMEM_UNPACK24_0 + ((src->fwXmBase + CS35L41_HALO_STATE_WORD_OFF) * 4U), &dst->haloState);
            }
            readReg32(a, CS35L41_DSP_MBOX_2, &dst->mbox2);
            readReg32(a, CS35L41_PWR_CTRL1, &dst->pwrCtrl1);
            readReg32(a, CS35L41_PWR_CTRL2, &dst->pwrCtrl2);
            readReg32(a, CS35L41_PWR_CTRL3, &dst->pwrCtrl3);
            readReg32(a, CS35L41_PLL_CLK_CTRL, &dst->pllClkCtrl);
            readReg32(a, CS35L41_SP_ENABLES, &dst->spEnables);
            readReg32(a, CS35L41_SP_FORMAT, &dst->spFormat);
            readReg32(a, CS35L41_SP_FRAME_RX_SLOT, &dst->spRxSlot);
            readReg32(a, CS35L41_DAC_PCM1_SRC, &dst->dacSrc);
            readReg32(a, CS35L41_AMP_GAIN_CTRL, &dst->ampGain);
            readReg32(a, CS35L41_AMP_DIG_VOL_CTRL, &dst->ampDigVol);
            readReg32(a, CS35L41_IRQ1_STATUS1, &dst->irqStatus1);
            readReg32(a, CS35L41_IRQ1_STATUS3, &dst->irqStatus3);
            readReg32(a, CS35L41_IRQ1_RAW_STATUS3, &dst->irqRawStatus3);
            readReg32(a, CS35L41_CLOCK_DETECT_1, &dst->vbstMon);
            readReg32(a, CS35L41_TST_FS_MON0, &dst->tempMon);
        }
    }
    IOLockUnlock(fLock);
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::readChipRegister(uint32_t ampIdx, uint32_t reg, uint32_t *valOut) {
    if (!fLock || !valOut || ampIdx >= fNumAmps) {
        return kIOReturnBadArgument;
    }
    IOLockLock(fLock);
    IOReturn ret = readReg32(fAmps[ampIdx].i2cAddr, reg, valOut);
    IOLockUnlock(fLock);
    return ret;
}

IOReturn GA402XVCS35L41::setPlaybackMode(uint32_t mode) {
    if (!fLock || mode > kGA402XVModeForceOff) {
        return kIOReturnBadArgument;
    }
    IOLockLock(fLock);
    fPlaybackMode = static_cast<uint8_t>(mode);
    fIdleTicks = 0;
    if (mode == kGA402XVModeForceOn) {
        startPlaybackLocked();
    } else if (mode == kGA402XVModeForceOff) {
        stopPlaybackLocked();
    } else {
        uint32_t hdaSt = queryHdaOutputState();
        fHdaEngineState = hdaSt;
        if (hdaSt != 0U && !fActivePlayback) {
            startPlaybackLocked();
        } else if (hdaSt == 0U && fActivePlayback) {
            stopPlaybackLocked();
        }
    }
    IOLockUnlock(fLock);
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41::reinitializeAll() {
    if (!fLock) {
        return kIOReturnNotReady;
    }
    IOLockLock(fLock);
    if (fActivePlayback) {
        stopPlaybackLocked();
    }
    initializeAllLocked();
    publishRegistryMetadata();
    IOLockUnlock(fLock);
    return kIOReturnSuccess;
}
