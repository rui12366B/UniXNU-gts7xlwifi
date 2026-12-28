# SM-T970 experimental stage-0 memory target

This is a local-build candidate for the observed 8-GB SM-T970, board `<8 6>`, SM8250 v2.1. It is not a Windows installation image or a boot-tested UEFI port. It intentionally stops at a DXE RAM checkpoint. No device write, firmware flashing, partition change or new boot image is part of this source target.

The independent `Platform/Samsung/sm8250/gts7xlwifi.dsc` and `.fdf` build device-scoped SEC, the EDK II DXE core and `Stage0CheckpointDxe`. The checkpoint's TRUE dependency lets DXE dispatch it before the final architecture-protocol completeness check. The driver writes one RAM record and calls `CpuDeadLoop()`. It does not provide the architecture protocols required to boot Windows. No UFS, USB, disk, filesystem, variables, display, BDS, shell or installer driver is included. SimpleInit's package metadata supplies only the existing FDT-pointer PCD declaration; no SimpleInit code is linked. Device `PlatformPrePiLib` performs no MMIO, serial, framebuffer or watchdog setup.

## Evidence and conservative allocation

The recovery live DT hash is `f3e1ba3e24b55680c5de19709c8d981462896d1cbc8a5b100a4d9d64527dd3c7`. It reports three DRAM banks totaling 8,517,582,848 bytes and 30 static reserved ranges. Selected Android image DTB 1 plus separate DTBO 4 adds the XBL UEFI log at `0x80880000 + 0x14000`. Subsequent Android readback confirms those indexes and revision 6. The evidence table preserves the union of 31 ranges, including live-added UH heap, recovery HDM/RKP and high-address RDX. It does not confuse node unit-address text with `reg` values.

The candidate window `0xc0000000..0xd0000000` is in observed DRAM and intersects none of those 31 ranges. All other observed DRAM remains reserved and is omitted from MMU mappings. The 69-MiB gap before `0xc0000000` is not described as RAM.

| Use | Base | Size | Policy |
|---|---:|---:|---|
| Candidate pool, excluding stack | `0xc0000000` | `0x0dfc0000` | Only conventional RAM |
| Initial and HOB stack | `0xcdfc0000` | `0x00040000` | Boot-services data |
| FD | `0xce000000` | `0x00700000` | Boot-services code |
| Vector storage | `0xcf000000` | `0x00010000` | Boot-services data |
| Incoming FDT pointer store | `0xcf010000` | `0x00001000` | Boot-services data |
| Checkpoint buffer | `0xcf020000` | `0x00010000` | Boot-services data |
| Remaining candidate gaps | — | — | Reserved, unmapped |

The initial stack matches the stack computed by PrePi from pool-end minus stack-size. Early assembly stores the incoming FDT pointer at a single-instruction-encodable address outside the pool. The old SM8250 `0x80650000` pointer store is inside this tablet's XBL/AOP reservation and is not used. Stage 0 does not dereference the incoming FDT; there is no runtime model/RAM validation before initial writes. It is locked to this captured device profile.

`MemoryEvidence.c` and `BoardMemoryData.inc` are pure data validation. `MemoryInitPeiLib.c` validates the profile and map, publishes HOBs, and configures the MMU using only mapped candidate regions. Validation failures stop even with DebugLib disabled. The `SYS_MEM_CAP` tested capability is EDK II resource metadata, not a claim that physical memory was tested. Hardware faults and firmware interference have not been excluded.

## Diagnostic record

`Stage0CheckpointDxe.c` writes eight little-endian UINT64 values at `0xcf020000`, flushes that record to memory and stops. Fields are magic `0x3047415453375447`, format version `1`, milestone `0x445845` (DXE), profile-validation result, image handle, system table pointer, candidate start, and candidate end. Magic is committed last. A successful local compile does not mean this record has ever been produced on hardware.

The display, hardware watchdog and USB remain untouched. A black screen or watchdog reset would be inconclusive. A recoverable checkpoint readback or other observable diagnostic path must be designed before any execution attempt; reset-time retention of this RAM record is unknown. The firmware does not implement an OS handoff, shutdown or reboot path.

## Outstanding boot-chain work

Static memory evidence supports an experimental allocation, but does not establish every bootloader allocation lifetime. The saved Samsung v2 headers contain small address fields whose effective runtime interpretation cannot be treated as confirmed physical placements. A future payload's loaded kernel/FD, ramdisk, FDT, decompress buffers and entry trampoline must be analyzed together, with actual handoff state, before execution. Recovery kernel allocations do not prove an area was unused while the bootloader was active. The original TWRP image must remain a recoverable path.

The thirteen dynamic recovery pools describe Linux allocation policy; this target neither instantiates them nor claims their old runtime contents are persistent firmware reservations. Additional Android live bootloader fixups remain unobserved. There is no usable GOP framebuffer evidence; panel geometry and splash reservation alone are insufficient. Windows ACPI, clocks, storage, input, USB, graphics, power management and drivers are later independent tasks.

## Local checks

From the workspace root, `work/device-tree-analysis/generate_memory_evidence.py` regenerates evidence tables from the captured profile; `verify_stage0_map.py` checks interval coverage, static exclusions, stack/PCD consistency and the three-module FD allowlist. The host C test checks unsafe ranges, bank gaps, misalignment and overflow. A separate `MemoryMapCheck.inf` UEFI application builds the same read-only evidence checker but is not embedded in the FD.

Build directly through EDK II using the device DSC. `configs/devices/gts7xlwifi.conf` deliberately rejects the generic `build.sh` wrapper so donor Android headers, BootShim and AVB packaging are not inherited. Packaging and all device execution remain separate, unperformed work.
