/* Target candidate only. This file was not integrated into the stage0 target.
 * Requires S7P_FS_EDK2 plus ArmLib and CacheMaintenanceLib. */
#ifndef S7P_FS_EDK2
#error Define S7P_FS_EDK2 only for an explicitly integrated EDK2 build.
#endif
#include "s7p_fullscreen_probe.h"
#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>

S7P_FS_PROBE_STATUS
S7pFsShowFinalCheckpoint(S7P_FS_PROBE_RECORD *Record)
{
  volatile CONST UINT32 *Imem =
    (volatile CONST UINT32 *)(UINTN)S7P_FS_IMEM_COOKIE_PA;
  S7P_FS_COOKIE Cookie;
  S7P_FS_WRITE_PLAN Plan;
  S7P_FS_PROBE_STATUS Status;
  UINTN Block;
  UINTN Word;
  volatile UINT32 *Destination;

  if (Record == NULL) {
    return S7pFsProbeInvalidArgument;
  }
  /* Persist entry before a potentially faulting IMEM access. The caller's RAM
   * checkpoint stays independent of whether a screen change is observed. */
  Record->Magic = 0x53375056U;
  Record->Version = 2; /* Version 2 records full-frame geometry. */
  Record->State = S7pFsVisualAttempted;
  Record->ValidationStatus = 0xffffffffU;
  Record->PlannedBytes = S7P_FS_FRAME_BYTES;
  Record->BytesWritten = 0;
  Record->Cookie.Flags = 0;
  Record->Cookie.Base = 0;
  Record->Cookie.Reserved = 0;
  Record->Cookie.Magic = 0;
  Record->Width = S7P_FS_WIDTH;
  Record->Height = S7P_FS_HEIGHT;
  Record->StrideBytes = S7P_FS_STRIDE_BYTES;
  Record->PixelBytes = S7P_FS_PIXEL_BYTES;
  for (Word = 0; Word < 2; ++Word) {
    Record->Reserved[Word] = 0;
  }
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();

  /* Caller must already map IMEM page as Device and full frame as
   * compatible Normal memory. An unmapped/secure read can fault here. */
  Cookie.Flags = Imem[0];
  Cookie.Base = Imem[1];
  Cookie.Reserved = Imem[2];
  Cookie.Magic = Imem[3];
  ArmDataSynchronizationBarrier();
  Status = S7pFsMakeWritePlan(&Cookie, &Plan);
  Record->Cookie = Cookie;
  Record->ValidationStatus = (UINT32)Status;
  Record->State = (Status == S7pFsProbeOk) ?
    S7pFsVisualCookieAccepted : S7pFsVisualInvalidCookie;
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();
  if (Status != S7pFsProbeOk) {
    return Status;
  }

  /* Fixed saved-firmware geometry: three full-width bands in one static
   * framebuffer. No DSI/MDP write, brightness control, trigger or refresh call.
   * Stores are not an atomic frame swap; ongoing scanout can see partial fill. */
  for (Block = 0; Block < Plan.BlockCount; ++Block) {
    Destination = (volatile UINT32 *)(UINTN)
      (Plan.Base + Plan.Blocks[Block].OffsetBytes);
    for (Word = 0; Word < Plan.Blocks[Block].LengthBytes / sizeof(UINT32); ++Word) {
      Destination[Word] = Plan.Blocks[Block].Bgrx;
    }
  }
  WriteBackDataCacheRange((VOID *)(UINTN)Plan.Base, Plan.TotalBytes);
  ArmDataSynchronizationBarrier();
  Record->BytesWritten = Plan.TotalBytes;
  Record->State = S7pFsVisualBufferFlushed;
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();
  return S7pFsProbeOk;
}
