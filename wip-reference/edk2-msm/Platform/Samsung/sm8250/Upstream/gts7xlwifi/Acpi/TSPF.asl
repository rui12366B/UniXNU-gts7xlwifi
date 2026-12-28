/* SPDX-License-Identifier: MIT
 * SM-T970 full-input inherited-state candidate.
 * Provider nodes are unchanged from the reviewed chip-probe SSDT.
 * Only one touch endpoint may be published; never also publish TSPB.
 * No power, reset, clock, scan, firmware-flash or MMIO AML methods.
 * Target gate TOUCH_FULL_INPUT_ENABLE defaults to zero.
 */
DefinitionBlock ("", "SSDT", 2, "SAMSNG", "TSPINPUT", 1)
{
    Scope (\_SB)
    {
        Device (GPI0)
        {
            Name (_HID, "QCOM250D")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x0F000000, 0x01000000)
                // Three 64-pin banks for 180 pins share one TLMM parent GSI.
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 240 }
            })
            Method (OFNI, 0, NotSerialized)
                { Return (Buffer (2) { 0xB4, 0x00 }) }
        }
        Device (QUP5)
        {
            Name (_HID, "QCOM2511")
            // Explicit software selector paired with reviewed Instance6,
            // OpMode FIFO0 and QUP0 registry settings, not a hardware ordinal.
            Name (_UID, 6)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x00994000, 0x00004000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 638 }
            })
        }
        Device (TSP0)
        {
            Name (_HID, "STFT190A")
            Name (_UID, One)
            Name (_STA, 0x0F)
            Name (_DEP, Package () { QUP5, GPI0 })
            Name (_CRS, ResourceTemplate ()
            {
                // 100kHz is a conservative connection request, not a measured
                // source clock. Preserve portrait sensor limits in the INF.
                I2cSerialBusV2 (0x0049, ControllerInitiated, 100000,
                    AddressingMode7Bit, "\\_SB.QUP5", 0,
                    ResourceConsumer, , Exclusive)
                // Pin15 of the real TLMM GPIO controller, NOT GSI15.
                // Linux stm,irq_type=8200 is LevelLow|OneShot; no wake claim.
                GpioInt (Level, ActiveLow, Exclusive, PullNone, 0,
                    "\\_SB.GPI0", 0, ResourceConsumer, , ) { 15 }
            })
        }
    }
}
