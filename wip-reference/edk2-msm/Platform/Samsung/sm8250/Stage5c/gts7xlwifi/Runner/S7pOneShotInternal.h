/** @file Private fixed-access operations; not a public MMIO interface.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_ONE_SHOT_INTERNAL_H
#define S7P_ONE_SHOT_INTERNAL_H
#include "S7pOneShot.h"
enum {
  IrqOpBrk=1, IrqOpUnmapped=2,
  IrqOpEl=16, IrqOpMpidr, IrqOpDaif, IrqOpVbar, IrqOpFreq, IrqOpCount,
  IrqOpTimerCtl, IrqOpCval, IrqOpSre, IrqOpCtlr, IrqOpPmr,
  IrqOpBpr, IrqOpIgrpen, IrqOpRpr,
  IrqOpLoad32=40, IrqOpLoad64, IrqOpLoad8,
  IrqOpSetTimer=64, IrqOpSetCval, IrqOpSetGroup, IrqOpStore32,
  IrqOpIar=80, IrqOpEoi=81
};
typedef struct { UINT64 Operation, Address, FaultPc, RecoveryPc, Active; } S7P_IRQ_ACCESS;
typedef struct { UINT64 X[31], Elr, Spsr, Padding; } S7P_IRQ_FRAME;
extern S7P_IRQ_EVIDENCE *S7pIrqEvidence;
extern S7P_IRQ_ACCESS S7pIrqAccessState;
extern UINT64 S7pIrqInHandler, S7pIrqKeepVector;
extern UINT8 S7pIrqVectors[], S7pIrqWaitStart[], S7pIrqWaitEnd[];
BOOLEAN S7pIrqAccess (UINT64 Operation, UINT64 Address, UINT64 *Value);
UINTN S7pIrqWindow (UINTN Mode);
UINTN S7pIrqWait (VOID);
UINTN S7pIrqBody (UINTN Mode);
UINTN S7pIrqSync (S7P_IRQ_FRAME *Frame);
VOID S7pIrqInterrupt (S7P_IRQ_FRAME *Frame);
VOID S7pIrqFatal (S7P_IRQ_FRAME *Frame, UINT64 Slot);
BOOLEAN S7pIrqAdmitSnapshot (CONST S7P_IRQ_SNAPSHOT *S);
BOOLEAN S7pIrqAcceptFault (CONST S7P_IRQ_ACCESS *A, UINT64 Esr, UINT64 Far, CONST S7P_IRQ_FRAME *F);

// Assembly offsets must remain synchronized with the public fixed ABI.
STATIC_ASSERT (sizeof (S7P_IRQ_FRAME) == 272, "IRQ frame ABI");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Magic) == 0, "IRQ Magic offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Version) == 8, "IRQ Version offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Size) == 16, "IRQ Size offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Outcome) == 24, "IRQ Outcome offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FirstFailure) == 32, "IRQ FirstFailure offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, CleanupStatus) == 40, "IRQ CleanupStatus offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, PendingAction) == 48, "IRQ PendingAction offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ActionCount) == 56, "IRQ ActionCount offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, DirtyMask) == 64, "IRQ DirtyMask offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, RestoreVerifiedMask) == 72, "IRQ RestoreVerifiedMask offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Frequency) == 80, "IRQ Frequency offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, StartTick) == 88, "IRQ StartTick offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Compare) == 96, "IRQ Compare offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Deadline) == 104, "IRQ Deadline offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, UnmaskTick) == 112, "IRQ UnmaskTick offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqTick) == 120, "IRQ IrqTick offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ReturnTick) == 128, "IRQ ReturnTick offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, CleanupStart) == 136, "IRQ CleanupStart offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, CleanupEnd) == 144, "IRQ CleanupEnd offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, WaitReads) == 152, "IRQ WaitReads offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, StagnantReads) == 160, "IRQ StagnantReads offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqEntries) == 168, "IRQ IrqEntries offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IarReads) == 176, "IRQ IarReads offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, OwnedCount) == 184, "IRQ OwnedCount offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, UnexpectedCount) == 192, "IRQ UnexpectedCount offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, SpuriousCount) == 200, "IRQ SpuriousCount offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, EoiWrites) == 208, "IRQ EoiWrites offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, DirWrites) == 216, "IRQ DirWrites offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IarRaw) == 224, "IRQ IarRaw offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqElr) == 232, "IRQ IrqElr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqSpsr) == 240, "IRQ IrqSpsr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ReturnSpsr) == 248, "IRQ ReturnSpsr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqTimerCtl) == 256, "IRQ IrqTimerCtl offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, TimerStopCtl) == 264, "IRQ TimerStopCtl offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, EoiCompleted) == 272, "IRQ EoiCompleted offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, IrqReturned) == 280, "IRQ IrqReturned offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, OriginalVbar) == 288, "IRQ OriginalVbar offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FinalVbar) == 296, "IRQ FinalVbar offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, PrivateVbar) == 304, "IRQ PrivateVbar offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, OriginalDaif) == 312, "IRQ OriginalDaif offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FinalDaif) == 320, "IRQ FinalDaif offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultCount) == 328, "IRQ FaultCount offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultEsr) == 336, "IRQ FaultEsr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultElr) == 344, "IRQ FaultElr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultFar) == 352, "IRQ FaultFar offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultSpsr) == 360, "IRQ FaultSpsr offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultAddress) == 368, "IRQ FaultAddress offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, FaultOperation) == 376, "IRQ FaultOperation offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, RecoveryPc) == 384, "IRQ RecoveryPc offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Fatal) == 392, "IRQ Fatal offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, BrkPassed) == 400, "IRQ BrkPassed offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, AbortPassed) == 408, "IRQ AbortPassed offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ReturnSafe) == 416, "IRQ ReturnSafe offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, VectorState) == 424, "IRQ VectorState offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, Armed) == 432, "IRQ Armed offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, PollReads) == 440, "IRQ PollReads offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ScanValidBefore) == 448, "IRQ ScanValidBefore offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ScanValidAfter) == 456, "IRQ ScanValidAfter offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, TimerMayHaveFired) == 464, "IRQ TimerMayHaveFired offset");
STATIC_ASSERT (OFFSET_OF (S7P_IRQ_EVIDENCE, ReservedHeader) == 472, "IRQ ReservedHeader offset");
STATIC_ASSERT (S7pIrqCounter == 8 && S7pIrqTimeout == 9 && S7pIrqBound == 14 && S7pIrqEarlyIrq == 16, "IRQ assembly outcome codes");
#endif
