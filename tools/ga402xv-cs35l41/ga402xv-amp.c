#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "GA402XVCS35L41Shared.h"

static io_connect_t open_amp_client(void) {
    io_service_t svc = IOServiceGetMatchingService(
        kIOMainPortDefault, IOServiceMatching("GA402XVCS35L41"));
    if (!svc) {
        fprintf(stderr, "Error: GA402XVCS35L41 service not found in IORegistry\n");
        return IO_OBJECT_NULL;
    }
    io_connect_t conn = IO_OBJECT_NULL;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &conn);
    IOObjectRelease(svc);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "Error: IOServiceOpen failed (0x%x)\n", kr);
        return IO_OBJECT_NULL;
    }
    return conn;
}

static const char *stage_name(uint8_t s) {
    switch (s) {
    case kGA402XVStageUninit:      return "UNINIT";
    case kGA402XVStageBootWaitFail: return "BOOT_WAIT_FAIL";
    case kGA402XVStageIdMismatch:  return "ID_MISMATCH";
    case kGA402XVStageErrataFail:  return "ERRATA_FAIL";
    case kGA402XVStageDspFail:     return "DSP_FAIL";
    case kGA402XVStageReadyBypass: return "READY_BYPASS";
    case kGA402XVStageReadyDsp:    return "READY_DSP";
    default:                       return "UNKNOWN";
    }
}

static const char *mode_name(uint8_t m) {
    switch (m) {
    case kGA402XVModeAuto:     return "auto";
    case kGA402XVModeForceOn:  return "force-on";
    case kGA402XVModeForceOff: return "force-off";
    default:                   return "unknown";
    }
}

static int cmd_status(io_connect_t conn) {
    GA402XVAmpStatus st;
    size_t sz = sizeof(st);
    kern_return_t kr = IOConnectCallStructMethod(
        conn, kGA402XVAmpCmdGetStatus, NULL, 0, &st, &sz);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "GetStatus failed: 0x%x\n", kr);
        return 1;
    }
    printf("GA402XV CS35L41 Driver Status (v%u)\n", st.structVersion);
    printf("  SubsysID=0x%08x HasDSD=%u Amps=%u GPIO_MMIO=%u ResetPin=%u SpkIdPin=%u SpkID=%d\n",
           st.subsysId, st.hasDsd, st.numAmps, st.gpioMapped,
           st.resetPin, st.spkidPin, st.spkidVal);
    printf("  HDAEngineState=%u PlaybackMode=%s ActivePlayback=%u\n",
           st.hdaEngineState, mode_name(st.playbackMode), st.activePlayback);
    printf("  ACPI GPIOs (%u):", st.numGpioPins);
    for (uint8_t i = 0; i < st.numGpioPins && i < kGA402XVMaxGpioPins; i++) {
        printf(" [pin=%u type=%u init=0x%08x]", st.gpioPins[i], st.gpioTypes[i], st.gpioInitialReg[i]);
    }
    printf("\n");
    for (uint8_t i = 0; i < st.numAmps && i < kGA402XVMaxAmps; i++) {
        const GA402XVAmpChipStatus *a = &st.amps[i];
        printf("\n  Amp[%u] @ I2C 0x%02x (%s): present=%u stage=%s err=0x%x\n",
               i, a->i2cAddr, a->spkPos == 0 ? "Left" : "Right",
               a->present, stage_name(a->initStage), a->lastErr);
        printf("    DEVID=0x%08x REVID=0x%08x RELID=0x%08x OTPID=0x%08x\n",
               a->devId, a->revId, a->relId, a->otpId);
        printf("    DSP_RUN=%u HALO_STATE=%u MBOX2=%u PLAYBACK=%u\n",
               a->dspRunning, a->haloState, a->mbox2, a->playbackActive);
        printf("    PWR_CTRL=(0x%08x, 0x%08x, 0x%08x) PLL_CLK=0x%08x\n",
               a->pwrCtrl1, a->pwrCtrl2, a->pwrCtrl3, a->pllClkCtrl);
        printf("    SP_EN=0x%08x SP_FMT=0x%08x RX_SLOT=0x%08x DAC_SRC=0x%08x\n",
               a->spEnables, a->spFormat, a->spRxSlot, a->dacSrc);
        printf("    AMP_GAIN=0x%08x DIG_VOL=0x%08x\n",
               a->ampGain, a->ampDigVol);
        printf("    IRQ1_STS1=0x%08x IRQ1_STS3=0x%08x RAW_STS3=0x%08x PLL_LOCK=%u\n",
               a->irqStatus1, a->irqStatus3, a->irqRawStatus3, (a->irqRawStatus3 >> 1) & 1U);
        printf("    CLK_DET1=0x%08x FS_MON0=0x%08x\n",
               a->vbstMon, a->tempMon);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <status | reg <ampIdx> <hexReg> | auto | force-on | force-off | reinit>\n", argv[0]);
        return 1;
    }
    io_connect_t conn = open_amp_client();
    if (!conn) {
        return 1;
    }

    int rc = 0;
    if (strcmp(argv[1], "status") == 0) {
        rc = cmd_status(conn);
    } else if (strcmp(argv[1], "reg") == 0 && argc >= 4) {
        uint64_t in[2] = { strtoull(argv[2], NULL, 0), strtoull(argv[3], NULL, 16) };
        uint64_t out[1] = { 0 };
        uint32_t outCnt = 1;
        kern_return_t kr = IOConnectCallScalarMethod(
            conn, kGA402XVAmpCmdReadReg, in, 2, out, &outCnt);
        if (kr != KERN_SUCCESS) {
            fprintf(stderr, "ReadReg failed: 0x%x\n", kr);
            rc = 1;
        } else {
            printf("amp[%llu] reg[0x%08llx] = 0x%08llx\n", in[0], in[1], out[0]);
        }
    } else if (strcmp(argv[1], "auto") == 0 ||
               strcmp(argv[1], "force-on") == 0 ||
               strcmp(argv[1], "force-off") == 0) {
        uint64_t m = kGA402XVModeAuto;
        if (strcmp(argv[1], "force-on") == 0) m = kGA402XVModeForceOn;
        else if (strcmp(argv[1], "force-off") == 0) m = kGA402XVModeForceOff;
        kern_return_t kr = IOConnectCallScalarMethod(
            conn, kGA402XVAmpCmdSetMode, &m, 1, NULL, NULL);
        if (kr != KERN_SUCCESS) {
            fprintf(stderr, "SetMode failed: 0x%x\n", kr);
            rc = 1;
        } else {
            printf("Playback mode set to %s\n", argv[1]);
        }
    } else if (strcmp(argv[1], "reinit") == 0) {
        kern_return_t kr = IOConnectCallScalarMethod(
            conn, kGA402XVAmpCmdReinit, NULL, 0, NULL, NULL);
        if (kr != KERN_SUCCESS) {
            fprintf(stderr, "Reinit failed: 0x%x\n", kr);
            rc = 1;
        } else {
            printf("Reinitialized CS35L41 amps\n");
        }
    } else {
        fprintf(stderr, "Unknown command: %s\n", argv[1]);
        rc = 1;
    }

    IOServiceClose(conn);
    return rc;
}
