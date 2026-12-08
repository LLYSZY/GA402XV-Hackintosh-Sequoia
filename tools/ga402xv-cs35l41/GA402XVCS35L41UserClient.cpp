#include "GA402XVCS35L41UserClient.hpp"
#include <IOKit/IOLib.h>

#define super IOUserClient
OSDefineMetaClassAndStructors(GA402XVCS35L41UserClient, IOUserClient)

static const IOExternalMethodDispatch sDispatches[kGA402XVAmpCmdCount] = {
    [kGA402XVAmpCmdGetStatus] = {
        (IOExternalMethodAction)&GA402XVCS35L41UserClient::sGetStatus,
        0, 0,
        0, sizeof(GA402XVAmpStatus)
    },
    [kGA402XVAmpCmdReadReg] = {
        (IOExternalMethodAction)&GA402XVCS35L41UserClient::sReadReg,
        2, 0,
        1, 0
    },
    [kGA402XVAmpCmdSetMode] = {
        (IOExternalMethodAction)&GA402XVCS35L41UserClient::sSetMode,
        1, 0,
        0, 0
    },
    [kGA402XVAmpCmdReinit] = {
        (IOExternalMethodAction)&GA402XVCS35L41UserClient::sReinit,
        0, 0,
        0, 0
    },
};

bool GA402XVCS35L41UserClient::start(IOService *provider) {
    if (!super::start(provider)) {
        return false;
    }
    fDriver = OSDynamicCast(GA402XVCS35L41, provider);
    if (!fDriver) {
        return false;
    }
    return true;
}

void GA402XVCS35L41UserClient::stop(IOService *provider) {
    fDriver = nullptr;
    super::stop(provider);
}

IOReturn GA402XVCS35L41UserClient::clientClose() {
    terminate();
    return kIOReturnSuccess;
}

IOReturn GA402XVCS35L41UserClient::externalMethod(
    uint32_t selector,
    IOExternalMethodArguments *arguments,
    IOExternalMethodDispatch *dispatch,
    OSObject *target,
    void *reference) {
    if (selector >= kGA402XVAmpCmdCount) {
        return kIOReturnUnsupported;
    }
    dispatch = const_cast<IOExternalMethodDispatch *>(&sDispatches[selector]);
    target = this;
    return super::externalMethod(selector, arguments, dispatch, target, reference);
}

IOReturn GA402XVCS35L41UserClient::sGetStatus(
    OSObject *target, void *ref, IOExternalMethodArguments *args) {
    (void)ref;
    GA402XVCS35L41UserClient *uc = OSDynamicCast(GA402XVCS35L41UserClient, target);
    if (!uc || !uc->fDriver || !args->structureOutput ||
        args->structureOutputSize < sizeof(GA402XVAmpStatus)) {
        return kIOReturnBadArgument;
    }
    GA402XVAmpStatus *out = reinterpret_cast<GA402XVAmpStatus *>(args->structureOutput);
    args->structureOutputSize = sizeof(GA402XVAmpStatus);
    return uc->fDriver->getStatusSnapshot(out);
}

IOReturn GA402XVCS35L41UserClient::sReadReg(
    OSObject *target, void *ref, IOExternalMethodArguments *args) {
    (void)ref;
    GA402XVCS35L41UserClient *uc = OSDynamicCast(GA402XVCS35L41UserClient, target);
    if (!uc || !uc->fDriver || args->scalarInputCount < 2 || args->scalarOutputCount < 1) {
        return kIOReturnBadArgument;
    }
    uint32_t val = 0;
    IOReturn ret = uc->fDriver->readChipRegister(
        static_cast<uint32_t>(args->scalarInput[0]),
        static_cast<uint32_t>(args->scalarInput[1]),
        &val);
    args->scalarOutput[0] = val;
    return ret;
}

IOReturn GA402XVCS35L41UserClient::sSetMode(
    OSObject *target, void *ref, IOExternalMethodArguments *args) {
    (void)ref;
    GA402XVCS35L41UserClient *uc = OSDynamicCast(GA402XVCS35L41UserClient, target);
    if (!uc || !uc->fDriver || args->scalarInputCount < 1) {
        return kIOReturnBadArgument;
    }
    return uc->fDriver->setPlaybackMode(static_cast<uint32_t>(args->scalarInput[0]));
}

IOReturn GA402XVCS35L41UserClient::sReinit(
    OSObject *target, void *ref, IOExternalMethodArguments *args) {
    (void)ref;
    (void)args;
    GA402XVCS35L41UserClient *uc = OSDynamicCast(GA402XVCS35L41UserClient, target);
    if (!uc || !uc->fDriver) {
        return kIOReturnNotReady;
    }
    return uc->fDriver->reinitializeAll();
}
