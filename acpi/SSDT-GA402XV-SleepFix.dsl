/*
 * SSDT-GA402XV-SleepFix - stop USB/USB4 instant wake on macOS (GA402XV, S0ix only, no _S3).
 * REQUIRES the OpenCore ACPI patches in oc-acpi-patch-sleepfix.plist:
 *   _PRW -> XPRW, TableSignature SSDT, OemTableId INTGPP01 and INTGPP03 only.
 * Wake data from this machine's firmware (acpidump 2026-12-10):
 *   GP17.XHC0/XHC1 {0x19,3}; GP19.XHC2/3/4 {0x1A,3}; GP19.NHI0/1 {0x1A,4};
 *   GP11, GP12, GP11.SWUS, GP12.SWUS {0x1A,4} (kept unchanged).
 * Non-Darwin OSes always get the original XPRW result.
 */
DefinitionBlock ("", "SSDT", 2, "GA402X", "SLEEPFIX", 0x00001000)
{
    External (_SB_.PCI0.GP17.XHC0, DeviceObj)
    External (_SB_.PCI0.GP17.XHC1, DeviceObj)
    External (_SB_.PCI0.GP19.XHC2, DeviceObj)
    External (_SB_.PCI0.GP19.XHC3, DeviceObj)
    External (_SB_.PCI0.GP19.XHC4, DeviceObj)
    External (_SB_.PCI0.GP19.NHI0, DeviceObj)
    External (_SB_.PCI0.GP19.NHI1, DeviceObj)
    External (_SB_.PCI0.GP11, DeviceObj)
    External (_SB_.PCI0.GP12, DeviceObj)
    External (_SB_.PCI0.GP11.SWUS, DeviceObj)
    External (_SB_.PCI0.GP12.SWUS, DeviceObj)
    External (_SB_.PCI0.GP17.XHC0.XPRW, MethodObj)
    External (_SB_.PCI0.GP17.XHC1.XPRW, MethodObj)
    External (_SB_.PCI0.GP19.XHC2.XPRW, MethodObj)
    External (_SB_.PCI0.GP19.XHC3.XPRW, MethodObj)
    External (_SB_.PCI0.GP19.XHC4.XPRW, MethodObj)
    External (_SB_.PCI0.GP19.NHI0.XPRW, MethodObj)
    External (_SB_.PCI0.GP19.NHI1.XPRW, MethodObj)
    External (_SB_.PCI0.GP11.XPRW, MethodObj)
    External (_SB_.PCI0.GP12.XPRW, MethodObj)
    External (_SB_.PCI0.GP11.SWUS.XPRW, MethodObj)
    External (_SB_.PCI0.GP12.SWUS.XPRW, MethodObj)

    Scope (\_SB.PCI0.GP17.XHC0)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x19, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP17.XHC1)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x19, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP19.XHC2)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x1A, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP19.XHC3)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x1A, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP19.XHC4)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x1A, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP19.NHI0)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x1A, Zero }) }
            Return (XPRW ())
        }
    }
    Scope (\_SB.PCI0.GP19.NHI1)
    {
        Method (_PRW, 0, NotSerialized)
        {
            If (_OSI ("Darwin")) { Return (Package (0x02) { 0x1A, Zero }) }
            Return (XPRW ())
        }
    }
    /* bridges: renamed by the same table-wide patch, so forward unchanged */
    Scope (\_SB.PCI0.GP11) { Method (_PRW, 0, NotSerialized) { Return (XPRW ()) } }
    Scope (\_SB.PCI0.GP12) { Method (_PRW, 0, NotSerialized) { Return (XPRW ()) } }
    Scope (\_SB.PCI0.GP11.SWUS) { Method (_PRW, 0, NotSerialized) { Return (XPRW ()) } }
    Scope (\_SB.PCI0.GP12.SWUS) { Method (_PRW, 0, NotSerialized) { Return (XPRW ()) } }
}
