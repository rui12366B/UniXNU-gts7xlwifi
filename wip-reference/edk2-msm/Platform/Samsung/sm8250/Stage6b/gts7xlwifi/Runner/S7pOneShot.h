/** @file Fixed BSP-only one-shot IRQ diagnostic contract.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_ONE_SHOT_H
#define S7P_ONE_SHOT_H
#include <Base.h>

#define S7P_IRQ_MAGIC 0x3551524950375354ULL
#define S7P_IRQ_VERSION 1ULL
#define S7P_IRQ_EVIDENCE_ADDRESS 0xCF022000ULL
#define S7P_IRQ_MAX_FRAMES 8U
#define S7P_IRQ_MAX_SPI_WORDS 30U
#define S7P_IRQ_MAX_ACTIONS 64U
#define S7P_IRQ_PPI 27U
#define S7P_IRQ_BIT (1U << S7P_IRQ_PPI)
#define S7P_IRQ_POLL_LIMIT 1048576ULL
#define S7P_IRQ_WAIT_LIMIT 16777216ULL
#define S7P_IRQ_STAGNANT_LIMIT 65536ULL
#define S7P_IRQ_CLEANUP_NOT_RUN 0ULL
#define S7P_IRQ_CLEANUP_VERIFIED 1ULL
#define S7P_IRQ_CLEANUP_INCOMPLETE 2ULL
#define S7P_IRQ_VECTOR_ORIGINAL 0ULL
#define S7P_IRQ_VECTOR_RETAINED 1ULL

enum {
  S7pIrqNotRun = 0, S7pIrqReady = 1, S7pIrqPassed = 2,
  S7pIrqRejected = 3, S7pIrqFailedRestored = 4, S7pIrqCleanupFailed = 5
};
enum {
  S7pIrqNoError = 0, S7pIrqBadContext, S7pIrqReadFault, S7pIrqAdmission,
  S7pIrqTopology, S7pIrqOtherEnabled, S7pIrqLpiEnabled,
  S7pIrqReadback, S7pIrqCounter, S7pIrqTimeout, S7pIrqUnexpected,
  S7pIrqSpurious, S7pIrqAckFailure, S7pIrqRestore, S7pIrqBound,
  S7pIrqBadException, S7pIrqEarlyIrq
};
enum {
  S7pIrqSnapEl, S7pIrqSnapMpidr, S7pIrqSnapDaif, S7pIrqSnapVbar,
  S7pIrqSnapFreq, S7pIrqSnapCounter, S7pIrqSnapTimerCtl, S7pIrqSnapCval,
  S7pIrqSnapSre, S7pIrqSnapCtlr, S7pIrqSnapPmr, S7pIrqSnapBpr,
  S7pIrqSnapIgrpen, S7pIrqSnapRpr, S7pIrqSnapGicdPidr,
  S7pIrqSnapGicdTyper, S7pIrqSnapGicdCtlr, S7pIrqSnapBsp,
  S7pIrqSnapRdTyper, S7pIrqSnapRdCtlr, S7pIrqSnapWaker,
  S7pIrqSnapEnable, S7pIrqSnapPending, S7pIrqSnapActive,
  S7pIrqSnapConfig, S7pIrqSnapPriority, S7pIrqSnapGicdIidr,
  S7pIrqSnapValid, S7pIrqSnapCount
};
typedef struct { UINT64 Value[32]; } S7P_IRQ_SNAPSHOT;
typedef struct { UINT64 Base, Typer, Control, Enable; } S7P_IRQ_RD;
typedef struct {
  UINT32 SpiEnable[S7P_IRQ_MAX_SPI_WORDS];
  UINT32 SpiWords, FrameCount;
  S7P_IRQ_RD Rd[S7P_IRQ_MAX_FRAMES];
} S7P_IRQ_SCAN;
typedef struct { UINT64 Action, Intended, Readback, Result; } S7P_IRQ_ACTION;

// Action entries are append-only; Result: 0=pending, 1=verified, 2=failed.
enum {
  S7pIrqActTimerMask = 1, S7pIrqActPpiOn, S7pIrqActPpiOff,
  S7pIrqActCpuOn, S7pIrqActCpuOff, S7pIrqActDistOn, S7pIrqActDistOff,
  S7pIrqActCompare, S7pIrqActTimerArm, S7pIrqActIar,
  S7pIrqActIsrStop, S7pIrqActEoi, S7pIrqActPendingClear,
  S7pIrqActCompareRestore, S7pIrqActControlRestore
};
#define S7P_IRQ_DIRTY_TIMER 1ULL
#define S7P_IRQ_DIRTY_PPI 2ULL
#define S7P_IRQ_DIRTY_CPU 4ULL
#define S7P_IRQ_DIRTY_DIST 8ULL
#define S7P_IRQ_DIRTY_CVAL 16ULL
#define S7P_IRQ_DIRTY_PENDING 32ULL

typedef struct {
  UINT64 Magic, Version, Size, Outcome, FirstFailure, CleanupStatus;
  UINT64 PendingAction, ActionCount, DirtyMask, RestoreVerifiedMask;
  UINT64 Frequency, StartTick, Compare, Deadline, UnmaskTick, IrqTick;
  UINT64 ReturnTick, CleanupStart, CleanupEnd, WaitReads, StagnantReads;
  UINT64 IrqEntries, IarReads, OwnedCount, UnexpectedCount, SpuriousCount;
  UINT64 EoiWrites, DirWrites, IarRaw, IrqElr, IrqSpsr, ReturnSpsr;
  UINT64 IrqTimerCtl, TimerStopCtl, EoiCompleted, IrqReturned;
  UINT64 OriginalVbar, FinalVbar, PrivateVbar, OriginalDaif, FinalDaif;
  UINT64 FaultCount, FaultEsr, FaultElr, FaultFar, FaultSpsr;
  UINT64 FaultAddress, FaultOperation, RecoveryPc, Fatal;
  UINT64 BrkPassed, AbortPassed, ReturnSafe, VectorState, Armed;
  UINT64 PollReads, ScanValidBefore, ScanValidAfter, TimerMayHaveFired;
  UINT64 ReservedHeader[5];
  S7P_IRQ_SNAPSHOT Before, After;
  S7P_IRQ_SCAN ScanBefore, ScanAfter;
  S7P_IRQ_ACTION Actions[S7P_IRQ_MAX_ACTIONS];
  UINT64 ReservedTail[32];
} S7P_IRQ_EVIDENCE;

STATIC_ASSERT (sizeof (S7P_IRQ_SNAPSHOT) == 256, "IRQ snapshot ABI");
STATIC_ASSERT (sizeof (S7P_IRQ_SCAN) == 384, "IRQ scan ABI");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Before) == 512, "IRQ header ABI");
STATIC_ASSERT (sizeof (S7P_IRQ_EVIDENCE) == 4096, "IRQ evidence ABI");

// Fixed-address evidence page only. No caller supplied hardware address/callback.
// Prepare is read-only apart from temporary exception vectors/self-tests.
// Run performs cleanup on every returning branch. ReturnSafe=1 means I remains
// masked and integer caller context is restored. VectorState: 0=original,
// 1=private retained after incomplete cleanup. Only Passed is a successful IRQ.
// Higher-EL traps and nonresponding bus accesses cannot be timed out locally.
UINTN EFIAPI S7pOneShotPrepare (S7P_IRQ_EVIDENCE *Evidence);
UINTN EFIAPI S7pOneShotRun (S7P_IRQ_EVIDENCE *Evidence);
UINTN EFIAPI S7pOneShotCleanup (S7P_IRQ_EVIDENCE *Evidence);
#endif
