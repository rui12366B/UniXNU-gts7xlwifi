/* Optional device-local visual probe, enabled only by its platform feature PCD.
 * Requires S7P_PROBE_EDK2 plus ArmLib and CacheMaintenanceLib. */
#ifndef S7P_PROBE_EDK2
#error Define S7P_PROBE_EDK2 only for an explicitly integrated EDK2 build.
#endif
#include "s7p_probe.h"
#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>

S7P_PROBE_STATUS
S7pShowFinalCheckpoint(S7P_PROBE_RECORD *Record)
{
  volatile CONST UINT32 *Imem =
    (volatile CONST UINT32 *)(UINTN)S7P_IMEM_COOKIE_PA;
  S7P_COOKIE Cookie;
  S7P_WRITE_PLAN Plan;
  S7P_PROBE_STATUS Status;
  UINTN Block;
  UINTN Word;
  volatile UINT32 *Destination;

  if (Record == NULL) {
    return S7pProbeInvalidArgument;
  }
  /* Persist entry before a potentially faulting IMEM access. The caller's RAM
   * checkpoint stays independent of whether a screen change is observed. */
  Record->Magic = 0x53375056U;
  Record->Version = 1;
  Record->State = S7pVisualAttempted;
  Record->ValidationStatus = 0xffffffffU;
  Record->PlannedBytes = S7P_FB_PREFIX_BYTES;
  Record->BytesWritten = 0;
  Record->Cookie.Flags = 0;
  Record->Cookie.Base = 0;
  Record->Cookie.Reserved = 0;
  Record->Cookie.Magic = 0;
  for (Word = 0; Word < 6; ++Word) {
    Record->Reserved[Word] = 0;
  }
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();

  /* Caller must already map IMEM page as Device and framebuffer prefix as
   * compatible Normal memory. An unmapped/secure read can fault here. */
  Cookie.Flags = Imem[0];
  Cookie.Base = Imem[1];
  Cookie.Reserved = Imem[2];
  Cookie.Magic = Imem[3];
  ArmDataSynchronizationBarrier();
  Status = S7pMakeWritePlan(&Cookie, &Plan);
  Record->Cookie = Cookie;
  Record->ValidationStatus = (UINT32)Status;
  Record->State = (Status == S7pProbeOk) ?
    S7pVisualCookieAccepted : S7pVisualInvalidCookie;
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();
  if (Status != S7pProbeOk) {
    return Status;
  }

  /* Fixed contiguous prefix only: no geometry, pitch, graphics protocol,
   * DSI/MDP register, brightness control, trigger or panel refresh call. */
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
  Record->State = S7pVisualBufferFlushed;
  WriteBackDataCacheRange(Record, sizeof(*Record));
  ArmDataSynchronizationBarrier();
  return S7pProbeOk;
}
