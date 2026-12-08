#ifndef VOODOOI2C_BRIDGE_HPP
#define VOODOOI2C_BRIDGE_HPP

#include <IOKit/IOService.h>

// Exact layout verified against VoodooI2C.kext 2.9.1 disassembly:
// sizeof == 0x18 (24 bytes): address@+0, buffer@+8, flags@+16, length@+18.
struct VoodooI2CControllerBusMessage {
    UInt16 address;
    UInt8 *buffer;
    UInt16 flags;
    UInt16 length;
};

#define kVoodooI2CFlagRead 0x0001

// Links directly against __ZN25VoodooI2CControllerDriver11transferI2CEP29VoodooI2CControllerBusMessagei
// in com.alexandred.VoodooI2C (>= 2.0.0) without depending on VoodooI2C vtable layout.
class VoodooI2CControllerDriver : public IOService {
public:
    IOReturn transferI2C(VoodooI2CControllerBusMessage *messages, int number);
};

#endif // VOODOOI2C_BRIDGE_HPP
