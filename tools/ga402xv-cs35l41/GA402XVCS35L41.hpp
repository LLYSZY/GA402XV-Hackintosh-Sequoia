#ifndef GA402XV_CS35L41_HPP
#define GA402XV_CS35L41_HPP

#include <IOKit/IOService.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>

#include "GA402XVCS35L41Shared.h"
#include "CS35L41Regs.hpp"

struct GA402XVAmpContext {
    bool     present;
    uint8_t  i2cAddr;
    uint8_t  spkPos;     // 0 = Left, 1 = Right
    bool     dspRunning;
    bool     playbackActive;
    uint8_t  initStage;
    int32_t  lastErr;
    uint32_t devId;
    uint32_t revId;
    uint32_t relId;
    uint32_t otpId;
    uint32_t fwXmBase;
    uint32_t csplXmBase;
    uint32_t csplYmBase;
    uint32_t gpio1Func;
    uint32_t gpio2Func;
    int32_t  bstIndNh;
    int32_t  bstCapUf;
    int32_t  bstIpkMa;
};

class GA402XVCS35L41 : public IOService {
    OSDeclareDefaultStructors(GA402XVCS35L41)

public:
    bool init(OSDictionary *dictionary = nullptr) APPLE_KEXT_OVERRIDE;
    IOService *probe(IOService *provider, SInt32 *score) APPLE_KEXT_OVERRIDE;
    bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
    void stop(IOService *provider) APPLE_KEXT_OVERRIDE;
    void free() APPLE_KEXT_OVERRIDE;
    IOReturn setPowerState(unsigned long powerStateOrdinal, IOService *whatDevice) APPLE_KEXT_OVERRIDE;

    // Called from GA402XVCS35L41UserClient
    IOReturn getStatusSnapshot(GA402XVAmpStatus *outStatus);
    IOReturn readChipRegister(uint32_t ampIdx, uint32_t reg, uint32_t *valOut);
    IOReturn setPlaybackMode(uint32_t mode);
    IOReturn reinitializeAll();

private:
    IOService                 *fProvider{nullptr};
    IOACPIPlatformDevice      *fAcpiDev{nullptr};
    uint64_t                   fI2cPhysAddr{0xFEDD3000ULL};
    uint64_t                   fI2cPhysLen{0x1000ULL};
    IOMemoryDescriptor        *fI2cDesc{nullptr};
    IOMemoryMap               *fI2cMap{nullptr};
    volatile uint32_t         *fI2cBase{nullptr};
    uint32_t                   fTxFifoDepth{16};
    uint32_t                   fRxFifoDepth{16};
    uint32_t                   fSsHcnt{642};
    uint32_t                   fSsLcnt{749};
    uint32_t                   fFsHcnt{132};
    uint32_t                   fFsLcnt{239};
    uint32_t                   fSdaHold{65589};

    IOMemoryDescriptor        *fGpioDesc{nullptr};
    IOMemoryMap               *fGpioMap{nullptr};
    volatile uint32_t         *fGpioBase{nullptr};

    IOLock                    *fLock{nullptr};
    IOWorkLoop                *fWorkLoop{nullptr};
    IOTimerEventSource        *fTimer{nullptr};
    bool                       fStopping{false};
    bool                       fSleeping{false};
    bool                       fProviderOpened{false};

    // Parsed ACPI & Hardware Configuration
    uint32_t                   fSubsysId{0x10431463U};
    uint8_t                    fNumAmps{0};
    uint8_t                    fNumGpioPins{0};
    uint8_t                    fResetPin{0xFFU};
    uint8_t                    fSpkidPin{0xFFU};
    int32_t                    fResetCrsIdx{0};
    int32_t                    fSpkidCrsIdx{1};
    int32_t                    fSpkidVal{0};
    bool                       fHasDsd{false};
    uint16_t                   fGpioPins[kGA402XVMaxGpioPins]{};
    uint8_t                    fGpioTypes[kGA402XVMaxGpioPins]{};
    uint8_t                    fGpioRestrict[kGA402XVMaxGpioPins]{};
    uint32_t                   fGpioInitReg[kGA402XVMaxGpioPins]{};

    GA402XVAmpContext          fAmps[kGA402XVMaxAmps]{};

    // Playback state tracking
    uint32_t                   fHdaEngineState{0};
    uint8_t                    fPlaybackMode{kGA402XVModeAuto};
    bool                       fActivePlayback{false};
    uint32_t                   fIdleTicks{0};

    // ACPI & GPIO helpers
    bool     parseAcpiResources();
    void     parseAcpiDsd();
    uint32_t readSubsystemId();
    bool     mapAmdGpio();
    void     unmapAmdGpio();
    uint32_t readAmdGpioReg(uint16_t pin);
    void     writeAmdGpioReg(uint16_t pin, uint32_t val);
    void     pulseResetGpio();
    int32_t  readSpkidGpio();
    void     publishRegistryMetadata();

    // DesignWare I2C MMIO & Register helpers
    bool     mapI2cMmio(IOService *provider);
    void     unmapI2cMmio();
    uint32_t dwRead(uint32_t off);
    void     dwWrite(uint32_t off, uint32_t val);
    IOReturn dwToggleEnable(bool enable);
    void     dwProgramTimings();
    IOReturn dwTransfer(uint8_t addr, const uint8_t *tx, uint16_t txLen, uint8_t *rx, uint16_t rxLen);

    IOReturn i2cWriteRaw(uint8_t addr, const uint8_t *buf, uint16_t len);
    IOReturn i2cWriteReadRaw(uint8_t addr, const uint8_t *tx, uint16_t txLen, uint8_t *rx, uint16_t rxLen);
    IOReturn readReg32(uint8_t addr, uint32_t reg, uint32_t *valOut);
    IOReturn writeReg32(uint8_t addr, uint32_t reg, uint32_t val);
    IOReturn updateReg32(uint8_t addr, uint32_t reg, uint32_t mask, uint32_t val);
    IOReturn writeRegSeq(uint8_t addr, const CS35L41RegVal *seq, size_t count);
    IOReturn bulkWriteDsp(uint8_t addr, uint32_t baseReg, const uint8_t *data, size_t len);
    IOReturn readUnpack32(uint8_t addr, uint32_t baseReg, uint32_t *outWords, size_t count);

    // CS35L41 Initialization & DSP Lifecycle
    void     initializeAllLocked();
    bool     initSingleAmpLocked(uint8_t idx);
    IOReturn waitBootDone(uint8_t addr);
    IOReturn unlockTestKey(uint8_t addr);
    IOReturn lockTestKey(uint8_t addr);
    IOReturn unpackOtp(uint8_t addr);
    IOReturn configBoost(GA402XVAmpContext *amp);
    IOReturn configGpioPads(GA402XVAmpContext *amp);
    IOReturn configIrqAndSlots(uint8_t idx, GA402XVAmpContext *amp);
    IOReturn loadHaloDsp(uint8_t idx, GA402XVAmpContext *amp);
    IOReturn sendCsplMbox(uint8_t addr, uint32_t cmd, uint32_t expectedSts);

    // Playback sync
    void     startPlaybackLocked();
    void     stopPlaybackLocked();
    uint32_t queryHdaOutputState();
    void     onPollTimer();
    static void sPollTimerFired(OSObject *owner, IOTimerEventSource *sender);
};

#endif // GA402XV_CS35L41_HPP
