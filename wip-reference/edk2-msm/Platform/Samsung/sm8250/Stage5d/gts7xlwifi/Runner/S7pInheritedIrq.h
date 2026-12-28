/** Fixed inherited-timer plus one-IRQ transaction. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_INHERITED_IRQ_H
#define S7P_INHERITED_IRQ_H
#include "S7pOneShot.h"
#define S7P_INHERITED_MAGIC 0x3149524850375354ULL
#define S7P_INHERITED_VERSION 1ULL
#define S7P_INHERITED_ADDRESS 0xCF024000ULL
enum { S7pInheritedNotRun=0, S7pInheritedPassed=64, S7pInheritedFailedRestored=65, S7pInheritedRejected=66, S7pInheritedRestoreIncomplete=67, S7pInheritedPendingNotCleared=68 };
enum { S7pInheritedEntry=0, S7pInheritedSelfTests=1, S7pInheritedInitial=2, S7pInheritedFresh=3, S7pInheritedStopping=4, S7pInheritedObservingClear=5, S7pInheritedInnerPrepare=6, S7pInheritedInnerRun=7, S7pInheritedInnerReturned=8, S7pInheritedGateCheck=9, S7pInheritedRestoring=10, S7pInheritedObservingReassert=11, S7pInheritedFinalSnapshot=12, S7pInheritedComplete=13 };
#define S7P_IF_SELF_TESTS_PASSED (1ULL << 0)
#define S7P_IF_INITIAL_VALID (1ULL << 1)
#define S7P_IF_INITIAL_SCAN (1ULL << 2)
#define S7P_IF_FRESH_VERIFIED (1ULL << 3)
#define S7P_IF_STOP_ATTEMPTED (1ULL << 4)
#define S7P_IF_STOP_READBACK (1ULL << 5)
#define S7P_IF_CLEAR_OBSERVED (1ULL << 6)
#define S7P_IF_INNER_PREPARED (1ULL << 7)
#define S7P_IF_INNER_ENTERED (1ULL << 8)
#define S7P_IF_INNER_RETURNED (1ULL << 9)
#define S7P_IF_INNER_RESTORE_VERIFIED (1ULL << 10)
#define S7P_IF_FRESH_GATES_VERIFIED (1ULL << 11)
#define S7P_IF_RESTORE_ATTEMPTED (1ULL << 12)
#define S7P_IF_RESTORE_READBACK (1ULL << 13)
#define S7P_IF_FINAL_VALID (1ULL << 14)
#define S7P_IF_FINAL_SCAN (1ULL << 15)
#define S7P_IF_CONFIG_VERIFIED (1ULL << 16)
#define S7P_IF_CLEAR_TIMED_OUT (1ULL << 17)
#define S7P_IF_REASSERT_TIMED_OUT (1ULL << 18)
#define S7P_IF_EMERGENCY_STOP_ATTEMPTED (1ULL << 19)
#define S7P_IF_EMERGENCY_STOP_READBACK (1ULL << 20)
#define S7P_IG_DAIF_3C0 (1ULL << 0)
#define S7P_IG_PRIVATE_VBAR (1ULL << 1)
#define S7P_IG_TIMER_LOW_2 (1ULL << 2)
#define S7P_IG_ORIGINAL_CVAL (1ULL << 3)
#define S7P_IG_ALL_ORIGINAL_SCALAR_CONTROLS (1ULL << 4)
#define S7P_IG_QUIET_NS_SCAN_MATCHES (1ULL << 5)
#define S7P_IG_ALL_PRIVATE_ACTIVE_ZERO (1ULL << 6)
#define S7P_IG_INNER_NOT_ENTERED_OR_VERIFIED_CLEANUP (1ULL << 7)
#define S7P_INHERITED_GATES_ALL 0xFFULL
// Write status: 0=not attempted, 1=access+low-bit readback verified, 2=failed.
// OuterPendingWrite: 0=none, 1=initial stop, 2=restore, 3=emergency stop.
// Normal outer attempts=2. Any incomplete path permits at most one additional
// CTL2 emergency attempt, including after a possibly executed restore write.
typedef struct {
  UINT64 Magic;
  UINT64 Version;
  UINT64 Size;
  UINT64 Outcome;
  UINT64 FirstFailure;
  UINT64 OuterFirstFailure;
  UINT64 RestoreVerified;
  UINT64 Stage;
  UINT64 Flags;
  UINT64 OuterDirty;
  UINT64 OuterRestoreMask;
  UINT64 OuterPendingWrite;
  UINT64 TimerWriteAttempts;
  UINT64 TimerWriteCompleted;
  UINT64 StopWriteStatus;
  UINT64 RestoreWriteStatus;
  UINT64 InitialCtl;
  UINT64 InitialCval;
  UINT64 InitialPending;
  UINT64 InitialCounter;
  UINT64 StoppedCtl;
  UINT64 StoppedCval;
  UINT64 StoppedPending;
  UINT64 StoppedCounter;
  UINT64 FinalCtl;
  UINT64 FinalCval;
  UINT64 FinalPending;
  UINT64 FinalCounter;
  UINT64 ClearSeen;
  UINT64 ClearReads;
  UINT64 ClearStagnant;
  UINT64 ClearStart;
  UINT64 ClearEnd;
  UINT64 ReassertSeen;
  UINT64 ReassertReads;
  UINT64 ReassertStagnant;
  UINT64 ReassertStart;
  UINT64 ReassertEnd;
  UINT64 BudgetTicks;
  UINT64 PollLimit;
  UINT64 StallLimit;
  UINT64 InnerEntered;
  UINT64 InnerOutcome;
  UINT64 InnerFirstFailure;
  UINT64 InnerCleanup;
  UINT64 InnerDirty;
  UINT64 InnerRestoreMask;
  UINT64 InnerActionCount;
  UINT64 InnerIrqCount;
  UINT64 InnerIarReads;
  UINT64 InnerEoiWrites;
  UINT64 InnerDirWrites;
  UINT64 SelfTestFaultCountAfter;
  UINT64 InnerFaultCountAtEntry;
  UINT64 InnerFaultCountAtReturn;
  UINT64 OuterFaultCount;
  UINT64 LastFaultPhase;
  UINT64 TerminalStoppedVerified;
  UINT64 GateCheckFlags;
  UINT64 OriginalVbar;
  UINT64 FinalVbar;
  UINT64 OriginalDaif;
  UINT64 FinalDaif;
  UINT64 Reserved0;
  S7P_IRQ_SNAPSHOT InitialSnapshot, FinalSnapshot;
} S7P_INHERITED_IRQ;
STATIC_ASSERT (OFFSET_OF (S7P_INHERITED_IRQ, InitialSnapshot) == 512, "inherited header ABI");
STATIC_ASSERT (OFFSET_OF (S7P_INHERITED_IRQ, FinalSnapshot) == 768, "inherited final ABI");
STATIC_ASSERT (sizeof (S7P_INHERITED_IRQ) == 1024, "inherited record ABI");
// E action/dirty/restore-mask/Before/After describe only the inner transaction.
// E FirstFailure/Fault* cover the whole window; no fault evidence is cleared.
// H Inner* is locked before outer cleanup. E.Outcome mirrors final H.Outcome.
// TerminalStoppedVerified means a terminal fresh CTL low2 readback. It does not
// imply initial config restored. Incomplete retains private vector; ReturnSafe
// only proves the assembly epilogue restored integer context and masked DAIF.
UINTN EFIAPI S7pInheritedIrq (S7P_IRQ_EVIDENCE *E);
#endif
