/** @file Fixed BSP timer-control round trip; never enables IRQ delivery.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_TIMER_HANDOFF_H
#define S7P_TIMER_HANDOFF_H
#include "S7pOneShot.h"

#define S7P_HANDOFF_MAGIC 0x31464F4850375354ULL
#define S7P_HANDOFF_VERSION 1ULL
#define S7P_HANDOFF_ADDRESS 0xCF023000ULL

enum {
  S7pHandoffNotRun = 0,
  S7pHandoffSourceVerified = 32, S7pHandoffInconclusive = 33,
  S7pHandoffRejected = 34, S7pHandoffFailedRestored = 35,
  S7pHandoffRestoreIncomplete = 36
};
enum {
  S7pHandoffEntry = 0, S7pHandoffInitial = 1, S7pHandoffFresh = 2,
  S7pHandoffStopping = 3, S7pHandoffObservingClear = 4,
  S7pHandoffRestoring = 5, S7pHandoffObservingReassert = 6,
  S7pHandoffComplete = 7
};
#define S7P_HF_INITIAL_VALID       (1ULL << 0)
#define S7P_HF_INITIAL_SCAN        (1ULL << 1)
#define S7P_HF_FRESH_VERIFIED      (1ULL << 2)
#define S7P_HF_STOP_VALID          (1ULL << 3)
#define S7P_HF_FINAL_VALID         (1ULL << 4)
#define S7P_HF_FINAL_SCAN          (1ULL << 5)
#define S7P_HF_WRITE_ATTEMPTED     (1ULL << 6)
#define S7P_HF_STOP_READBACK       (1ULL << 7)
#define S7P_HF_RESTORE_READBACK    (1ULL << 8)
#define S7P_HF_CONFIG_VERIFIED     (1ULL << 9)
#define S7P_HF_CLEAR_TIMED_OUT     (1ULL << 10)
#define S7P_HF_REASSERT_TIMED_OUT  (1ULL << 11)

// Outcome 32 proves only the observed 1 -> 0 -> 1 source relationship and
// verified configuration restoration. 33 still verifies restoration, while
// recording an inconclusive relationship. 35 restores after an operation error.
// RestoreVerified is never a claim that elapsed time or pending provenance was
// restored. No writes to CVAL, GIC, ICC group, priority, IAR, EOIR, or DIR occur.
typedef struct {
  UINT64 Magic, Version, Size, Outcome, FirstFailure, RestoreVerified;
  UINT64 InitialCtl, InitialCval, InitialPending;
  UINT64 StopCtl, StopCval, StopPending;
  UINT64 FinalCtl, FinalCval, FinalPending;
  UINT64 ClearSeen, ReassertSeen, ClearReads, ReassertReads;
  UINT64 PollLimit, StallLimit, BudgetTicks;
  UINT64 StopStart, StopEnd, RestoreStart, RestoreEnd;
  UINT64 Stage, Flags, InitialCounter, FinalCounter;
  UINT64 Reserved[2];
  S7P_IRQ_SNAPSHOT StoppedSnapshot;
} S7P_TIMER_HANDOFF;
STATIC_ASSERT (OFFSET_OF (S7P_TIMER_HANDOFF, StoppedSnapshot) == 256, "handoff header ABI");
STATIC_ASSERT (sizeof (S7P_TIMER_HANDOFF) == 512, "handoff record ABI");

// E must be the same fixed 4KiB evidence address as the one-shot diagnostic.
// Handoff evidence is at the separate fixed S7P_HANDOFF_ADDRESS. This transaction
// is single use per boot. Legacy Run/Cleanup are unavailable after this call.
UINTN EFIAPI S7pTimerHandoff (S7P_IRQ_EVIDENCE *E);
#endif
