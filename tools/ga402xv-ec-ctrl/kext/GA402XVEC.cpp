// GA402XVEC - minimal ATKD.WMNB bridge for ASUS GA402XV (macOS 15.x, x86_64).
// Only allowlisted DEVS/DSTS IDs, hard value limits, writes off unless debug.ga402xvec_write=1.
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSData.h>
#include <sys/sysctl.h>
#include "../include/ga402xvec_abi.h"

static int gWriteEnable = 0;
SYSCTL_INT(_debug, OID_AUTO, ga402xvec_write, CTLFLAG_RW, &gWriteEnable, 0, "allow GA402XVEC EC writes");

static const uint32_t kMethodDEVS = 0x53564544; // 'DEVS'
static const uint32_t kMethodDSTS = 0x53545344; // 'DSTS'

class GA402XVEC : public IOService {
    OSDeclareDefaultStructors(GA402XVEC)
    IOACPIPlatformDevice *atk{nullptr};
    IOLock *lock{nullptr};
    bool sysctlUp{false};
public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn wmnb(uint32_t method, const uint32_t *args, uint32_t nargs, uint32_t *out);
    IOReturn readId(uint32_t id, uint32_t *out);
    IOReturn writeId(uint32_t id, const uint32_t *v, uint32_t n);
};
OSDefineMetaClassAndStructors(GA402XVEC, IOService)

bool GA402XVEC::start(IOService *provider) {
    if (!IOService::start(provider)) return false;
    atk = OSDynamicCast(IOACPIPlatformDevice, provider);
    if (!atk || atk->validateObject("WMNB") != kIOReturnSuccess) { IOLog("GA402XVEC: no WMNB\n"); return false; }
    lock = IOLockAlloc();
    if (!lock) return false;
    sysctl_register_oid(&sysctl__debug_ga402xvec_write); sysctlUp = true;
    registerService();
    IOLog("GA402XVEC: up (writes %s)\n", gWriteEnable ? "on" : "off");
    return true;
}

void GA402XVEC::stop(IOService *provider) {
    if (sysctlUp) { sysctl_unregister_oid(&sysctl__debug_ga402xvec_write); sysctlUp = false; }
    if (lock) { IOLockFree(lock); lock = nullptr; }
    IOService::stop(provider);
}

// WMNB(Arg0 instance, Arg1 method, Arg2 buffer of up to 5 dwords)
IOReturn GA402XVEC::wmnb(uint32_t method, const uint32_t *args, uint32_t nargs, uint32_t *out) {
    if (nargs < 1 || nargs > 5) return kIOReturnBadArgument;
    uint32_t buf[5] = {};
    for (uint32_t i = 0; i < nargs; i++) buf[i] = args[i];
    OSObject *p[3] = { OSNumber::withNumber(0ULL, 32), OSNumber::withNumber(method, 32), OSData::withBytes(buf, sizeof(buf)) };
    OSObject *res = nullptr;
    IOLockLock(lock);
    IOReturn r = (p[0] && p[1] && p[2]) ? atk->evaluateObject("WMNB", &res, p, 3) : kIOReturnNoMemory;
    IOLockUnlock(lock);
    for (auto *o : p) OSSafeReleaseNULL(o);
    if (r == kIOReturnSuccess && out) {
        OSNumber *n = OSDynamicCast(OSNumber, res);
        *out = n ? n->unsigned32BitValue() : 0xFFFFFFFE;
    }
    OSSafeReleaseNULL(res);
    return r;
}

IOReturn GA402XVEC::readId(uint32_t id, uint32_t *out) {
    if (!ga402xvec_id_readable(id)) return kIOReturnNotPermitted;
    return wmnb(kMethodDSTS, &id, 1, out);
}

IOReturn GA402XVEC::writeId(uint32_t id, const uint32_t *v, uint32_t n) {
    if (!gWriteEnable) return kIOReturnNotPermitted;
    if (!ga402xvec_validate_write(id, v, n)) return kIOReturnBadArgument;
    uint32_t a[5] = { id };
    for (uint32_t i = 0; i < n && i < 4; i++) a[i + 1] = v[i];
    uint32_t ret = 0;
    IOReturn r = wmnb(kMethodDEVS, a, n + 1, &ret);
    IOLog("GA402XVEC: DEVS 0x%08x -> %d / 0x%x\n", id, r, ret);
    return r;
}

// ---------------- user client ----------------
class GA402XVECClient : public IOUserClient {
    OSDeclareDefaultStructors(GA402XVECClient)
    GA402XVEC *drv{nullptr};
public:
    bool start(IOService *provider) override {
        drv = OSDynamicCast(GA402XVEC, provider);
        return drv && IOUserClient::start(provider);
    }
    IOReturn clientClose() override { terminate(); return kIOReturnSuccess; }
    IOReturn externalMethod(uint32_t sel, IOExternalMethodArguments *a, IOExternalMethodDispatch *, OSObject *, void *) override {
        if (!drv) return kIOReturnNotAttached;
        switch (sel) {
        case kGA402XVEC_Read:
            if (a->scalarInputCount != 1 || a->scalarOutputCount != 1) return kIOReturnBadArgument;
            { uint32_t v = 0; IOReturn r = drv->readId((uint32_t)a->scalarInput[0], &v); a->scalarOutput[0] = v; return r; }
        case kGA402XVEC_Write: {
            if (a->scalarInputCount < 2 || a->scalarInputCount > 5) return kIOReturnBadArgument;
            if (clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess) return kIOReturnNotPrivileged;
            uint32_t v[4] = {};
            uint32_t n = a->scalarInputCount - 1;
            for (uint32_t i = 0; i < n; i++) v[i] = (uint32_t)a->scalarInput[i + 1];
            return drv->writeId((uint32_t)a->scalarInput[0], v, n);
        }
        default: return kIOReturnUnsupported;
        }
    }
};
OSDefineMetaClassAndStructors(GA402XVECClient, IOUserClient)
