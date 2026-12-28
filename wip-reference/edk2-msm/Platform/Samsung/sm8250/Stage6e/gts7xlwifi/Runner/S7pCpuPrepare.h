/** @file Fixed BSP timer-control round trip; never enables IRQ delivery.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_CPU_PREPARE_H
#define S7P_CPU_PREPARE_H
#include "S7pOneShot.h"

#define S7P_HANDOFF_MAGIC 0x3152504350375354ULL
#define S7P_HANDOFF_VERSION 1ULL
#define S7P_HANDOFF_ADDRESS 0xCF024000ULL

enum {
  S7pHandoffNotRun = 0,
  S7pHandoffSourceVerified = 128, S7pHandoffInconclusive = 132,
  S7pHandoffRejected = 130, S7pHandoffFailedRestored = 129,
  S7pHandoffRestoreIncomplete = 131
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

// 128 means source held stopped for resident CPU installation; it is NOT restored.
// E.DirtyMask retains TIMER, CleanupStatus is zero, only TimerMask action exists.
// 129/132 prove original writable CTL/CVAL/config restored after failed prepare.
// 130 is prewrite rejection; 131 retains guarded vectors after incomplete restore.
// Reserved[0] is source-held ownership; Reserved[1] is irreversible publish seal.
#define S7P_HF_SOURCE_HELD (1ULL << 12)
#define S7P_HF_ROLLED_BACK (1ULL << 13)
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
UINTN EFIAPI S7pCpuPrepare (S7P_IRQ_EVIDENCE *E);
// Validate re-enters the guarded read-only window; succeeds only for current
// source stopped, fresh full NS quiet scan, and unchanged initial CVAL/config.
BOOLEAN EFIAPI S7pCpuPrepareValidate(VOID);
UINTN EFIAPI S7pCpuPrepareRollback(VOID);
BOOLEAN EFIAPI S7pCpuPrepareSeal(VOID);
#endif
