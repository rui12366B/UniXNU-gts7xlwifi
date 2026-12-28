// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM-T970 UFS enumeration candidate; no clock, rail, reset or SMMU programming.
// Resource evidence: Samsung recovery DT plus the pinned Pipa UFS namespace.
// Enable only for an explicit inherited-firmware handoff experiment.

DefinitionBlock ("", "SSDT", 2, "SAMSNG", "S7PUFS", 1)
{
    Scope (\_SB)
    {
        Device (UFS0)
        {
            Name (_HID, "QCOM24A5")
            Name (_UID, Zero)
            Name (_CCA, Zero)

            // This switch expresses the selected experiment, not a live
            // hardware readiness measurement or a replacement for PEP.
            Method (_STA, 0, NotSerialized)
            {
#ifdef S7P_UFS_INHERITED_HANDOFF_TEST
                Return (0x0F)
#else
                Return (Zero)
#endif
            }

            Name (_CRS, ResourceTemplate ()
            {
                // Host 01D84000+3000, PHY 01D87000+E00, ICE 01D90000+8000.
                // The 0x14000 combined aperture is also used by pinned Pipa.
                Memory32Fixed (ReadWrite, 0x01D84000, 0x00014000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
                {
                    297
                }
            })

            Device (DEV0)
            {
                // Preserve the donor's UFS memory-device address convention.
                Name (_ADR, 0x08)
                Name (_RMV, Zero)
            }
        }
    }
}
