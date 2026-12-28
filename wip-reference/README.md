# Galaxy Tab S7+ (SM-T970) source references — WIP

This branch collects **local development source references** for comparison with other SM8250 device ports. It does not contain the missing original UniXNU `firmware-t970` tree, a ready-to-flash iPadOS bootloader, or a verified HakiOS build. Do not flash files from this branch.

## Contents

### `edk2-msm/`
Device-specific source overlay from an older Windows-on-ARM UEFI development effort, based on [edk2-porting/edk2-msm](https://github.com/edk2-porting/edk2-msm) commit `e1952621f419f8db60ed28271264e1b5184c571d`. Local source checkpoint `ed1ffc73b50596725370af9e50a91e4d4c40d010` plus the device-specific working-tree changes. Includes memory maps, SEC/PrePi, DXE stages, CPU/MMU work, ACPI source, UFS/board initialization and device configuration. It is **not** an iPadOS UEFI implementation. Device-specific assumptions may not hold for other variants or hardware revisions.

This is an overlay for study, not a standalone repository or a tested build recipe. Compare to the base commit above. Compiled AML files and firmware blobs are deliberately not included (some ACPI source tables may require original upstream inputs when rebuilding). The original EDK II license is preserved alongside the overlay.

### `skyward-recovery/`
Selected SM-T970 recovery adaptation source, based on [kirklin/skyward](https://github.com/kirklin/skyward) commit `22528baeeb34681e82f8f5943eee84ea288bb6f9` (v0.2.0). Includes device configuration, boot image parsing, display/input, Wi-Fi bring-up, dual-boot management and UniXNU iPadOS boot-log reader. It is a source reference for comparison, not a full rebuildable Skyward checkout; experimental packaging/policy helpers and compiled outputs are omitted. The original GPL-3.0 license is included separately. The material in these two directories retains its upstream licenses, rather than inheriting a different license from the enclosing UniXNU repository.

## Testing status

These sources are historical development work, not a newly verified iPadOS image. The current HakiOS/iPadOS 27 work is separate. No new hardware testing was performed for this publication. No proprietary firmware, device backups, signed images, secret/trust keys or executable build outputs are included in this snapshot.

Please report SM-T970 and SM-T870 findings in [Issue #1](https://github.com/rui12366B/UniXNU-gts7xlwifi/issues/1), including device model, exact source or build revision, and whether the result is host-side or observed on real hardware.
