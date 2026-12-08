#ifndef GA402XV_CS35L41_SHARED_H
#define GA402XV_CS35L41_SHARED_H

#include <stdint.h>

#define kGA402XVMaxAmps 2
#define kGA402XVMaxGpioPins 8

enum {
    kGA402XVAmpCmdGetStatus = 0,
    kGA402XVAmpCmdReadReg   = 1,
    kGA402XVAmpCmdSetMode   = 2,
    kGA402XVAmpCmdReinit    = 3,
    kGA402XVAmpCmdCount     = 4
};

enum {
    kGA402XVModeAuto     = 0,
    kGA402XVModeForceOn  = 1,
    kGA402XVModeForceOff = 2
};

enum {
    kGA402XVStageUninit      = 0,
    kGA402XVStageBootWaitFail = 1,
    kGA402XVStageIdMismatch  = 2,
    kGA402XVStageErrataFail  = 3,
    kGA402XVStageDspFail     = 4,
    kGA402XVStageReadyBypass = 5,
    kGA402XVStageReadyDsp    = 6
};

#pragma pack(push, 1)
typedef struct {
    uint8_t  present;
    uint8_t  i2cAddr;
    uint8_t  spkPos;        // 0 = Left, 1 = Right
    uint8_t  dspRunning;
    uint8_t  playbackActive;
    uint8_t  initStage;
    uint16_t reserved0;
    int32_t  lastErr;
    uint32_t devId;
    uint32_t revId;
    uint32_t relId;
    uint32_t otpId;
    uint32_t haloState;
    uint32_t mbox2;
    uint32_t pwrCtrl1;
    uint32_t pwrCtrl2;
    uint32_t pwrCtrl3;
    uint32_t pllClkCtrl;
    uint32_t spEnables;
    uint32_t spFormat;
    uint32_t spRxSlot;
    uint32_t dacSrc;
    uint32_t ampGain;
    uint32_t ampDigVol;
    uint32_t irqStatus1;
    uint32_t irqStatus3;
    uint32_t irqRawStatus3;
    uint32_t vbstMon;
    uint32_t tempMon;
} GA402XVAmpChipStatus;

typedef struct {
    uint32_t structVersion; // 1
    uint32_t subsysId;
    uint8_t  numAmps;
    uint8_t  numGpioPins;
    uint8_t  resetPin;
    uint8_t  spkidPin;
    int32_t  spkidVal;
    uint32_t hdaEngineState;
    uint8_t  playbackMode;
    uint8_t  activePlayback;
    uint8_t  hasDsd;
    uint8_t  gpioMapped;
    uint16_t gpioPins[kGA402XVMaxGpioPins];
    uint8_t  gpioTypes[kGA402XVMaxGpioPins];
    uint32_t gpioInitialReg[kGA402XVMaxGpioPins];
    GA402XVAmpChipStatus amps[kGA402XVMaxAmps];
} GA402XVAmpStatus;
#pragma pack(pop)

#endif // GA402XV_CS35L41_SHARED_H
