/** @file
  Terminal stage-0 checkpoint: proves DXE dispatch only after a real device run.
  Always writes the reserved RAM checkpoint; optional exclusive display probes
  additionally write a bounded part of the captured splash reservation.
  No console, block I/O, filesystem, variable, reset, or boot-manager services.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/PcdLib.h>
#include "Gts7xlwifiMemoryProfile.h"
#include "s7p_probe.h"
#include "s7p_fullscreen_probe.h"

EFI_STATUS
EFIAPI
Stage0CheckpointEntry (IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{
  volatile UINT64 *Record = (volatile UINT64 *)(UINTN)0xCF020000;

  if (FeaturePcdGet (PcdGts7xlwifiVisualProbe) &&
      FeaturePcdGet (PcdGts7xlwifiFullScreenProbe)) {
    CpuDeadLoop ();
  }

  // A memory-only result. A separate recoverable readback path is still needed.
  Record[0] = 0;                  // Publish magic last.
  Record[1] = 1;                  // Format version.
  Record[2] = 0x445845;            // ASCII DXE milestone.
  Record[3] = Gts7xlwifiValidateMemoryProfile ();
  Record[4] = (UINTN)ImageHandle;
  Record[5] = (UINTN)SystemTable;
  Record[6] = 0xC0000000;
  Record[7] = 0xD0000000;
  MemoryFence ();
  Record[0] = 0x3047415453375447ULL; // G T 7 S T A G 0 in little endian.
  WriteBackDataCacheRange ((VOID *)(UINTN)Record, 8 * sizeof (UINT64));
  if (FeaturePcdGet (PcdGts7xlwifiFullScreenProbe)) {
    // Version 2 extends the independent 64-byte visual record with geometry.
    // Completion proves CPU writes/flush only, not an active panel scanout.
    S7pFsShowFinalCheckpoint ((S7P_FS_PROBE_RECORD *)(UINTN)(0xCF020000 + 64));
  } else if (FeaturePcdGet (PcdGts7xlwifiVisualProbe)) {
    // A bounded indication after the independent RAM checkpoint. A flushed
    // buffer does not itself prove that the panel continued refreshing.
    S7pShowFinalCheckpoint ((S7P_PROBE_RECORD *)(UINTN)(0xCF020000 + 64));
  }
  // Intentional terminal milestone; this image does not offer UEFI boot services
  // to an OS and does not attempt Windows or Android handoff.
  CpuDeadLoop ();
  return EFI_SUCCESS;
}
