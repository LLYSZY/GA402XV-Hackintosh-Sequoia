#ifndef GA402XV_CS35L41_USERCLIENT_HPP
#define GA402XV_CS35L41_USERCLIENT_HPP

#include <IOKit/IOUserClient.h>
#include "GA402XVCS35L41.hpp"

class GA402XVCS35L41UserClient : public IOUserClient {
    OSDeclareDefaultStructors(GA402XVCS35L41UserClient)

public:
    bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
    void stop(IOService *provider) APPLE_KEXT_OVERRIDE;
    IOReturn clientClose() APPLE_KEXT_OVERRIDE;
    IOReturn externalMethod(
        uint32_t selector,
        IOExternalMethodArguments *arguments,
        IOExternalMethodDispatch *dispatch = nullptr,
        OSObject *target = nullptr,
        void *reference = nullptr) APPLE_KEXT_OVERRIDE;

    static IOReturn sGetStatus(OSObject *target, void *ref, IOExternalMethodArguments *args);
    static IOReturn sReadReg(OSObject *target, void *ref, IOExternalMethodArguments *args);
    static IOReturn sSetMode(OSObject *target, void *ref, IOExternalMethodArguments *args);
    static IOReturn sReinit(OSObject *target, void *ref, IOExternalMethodArguments *args);

private:
    GA402XVCS35L41 *fDriver{nullptr};
};

#endif // GA402XV_CS35L41_USERCLIENT_HPP
