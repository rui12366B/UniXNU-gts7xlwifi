/** Validate backend evidence without reproducing its hardware state machine.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage5Policy.h"

#define SNAP_MASK ((1ULL << S7pIrqSnapValid) - 1)
#define HALF_RANGE (1ULL << 63)
#define RESTORE_REQUIRED (S7P_IRQ_DIRTY_TIMER | S7P_IRQ_DIRTY_PPI | S7P_IRQ_DIRTY_CPU | S7P_IRQ_DIRTY_DIST | S7P_IRQ_DIRTY_CVAL)

STATIC BOOLEAN Check (BOOLEAN Condition, UINTN Id, UINT64 *Passed, UINT64 *Failed)
{
  if (!Condition) { *Failed = Id; return FALSE; }
  *Passed |= 1ULL << (Id - 1);
  return TRUE;
}
#define CHECK(Condition, Id) do { if (!Check ((Condition), (Id), Passed, Failed)) { return EFI_COMPROMISED_DATA; } } while (0)

BOOLEAN Stage5EvidenceHeaderValid (CONST S7P_IRQ_EVIDENCE *E, UINTN Outcome)
{
  return E != NULL && E->Magic == S7P_IRQ_MAGIC && E->Version == S7P_IRQ_VERSION &&
    E->Size == sizeof (*E) && Outcome >= S7pIrqReady && Outcome <= S7pIrqCleanupFailed && E->Outcome == Outcome;
}

BOOLEAN Stage5EvidenceCanDisplay (CONST S7P_IRQ_EVIDENCE *E, UINTN Outcome)
{
  if (!Stage5EvidenceHeaderValid (E, Outcome) || E->ReturnSafe != 1 || E->FinalDaif != 0x3C0 ||
      E->FinalVbar == 0 || (E->FinalVbar & 0x7FF) != 0) { return FALSE; }
  if (E->VectorState == 0) { return E->FinalVbar == E->OriginalVbar; }
  if (E->VectorState == 1) { return E->FinalVbar == E->PrivateVbar; }
  return FALSE;
}

// Bounds/quiescence/readback checks only. Full affinity/Last/stride admission is
// owned by the single backend implementation and its independent tests.
STATIC BOOLEAN ScanValid (CONST S7P_IRQ_SCAN *S)
{
  UINTN I, J;
  if (S->FrameCount == 0 || S->FrameCount > S7P_IRQ_MAX_FRAMES || S->SpiWords == 0 || S->SpiWords > S7P_IRQ_MAX_SPI_WORDS) { return FALSE; }
  for (I = 0; I < S7P_IRQ_MAX_SPI_WORDS; I++) { if (S->SpiEnable[I] != 0) { return FALSE; } }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    if (I < S->FrameCount) {
      if (S->Rd[I].Base < 0x17A60000 || S->Rd[I].Base >= 0x17B60000 ||
          (S->Rd[I].Base & 0x1FFFF) != 0 || (S->Rd[I].Control & 1) != 0 || S->Rd[I].Enable != 0) { return FALSE; }
      for (J = 0; J < I; J++) { if (S->Rd[I].Base == S->Rd[J].Base) { return FALSE; } }
    } else if (S->Rd[I].Base || S->Rd[I].Typer || S->Rd[I].Control || S->Rd[I].Enable) { return FALSE; }
  }
  return TRUE;
}

STATIC BOOLEAN SameScan (CONST S7P_IRQ_SCAN *A, CONST S7P_IRQ_SCAN *B)
{
  UINTN I;
  if (A->SpiWords != B->SpiWords || A->FrameCount != B->FrameCount) { return FALSE; }
  for (I = 0; I < S7P_IRQ_MAX_SPI_WORDS; I++) { if (A->SpiEnable[I] != B->SpiEnable[I]) { return FALSE; } }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    if (A->Rd[I].Base != B->Rd[I].Base || A->Rd[I].Typer != B->Rd[I].Typer ||
        A->Rd[I].Control != B->Rd[I].Control || A->Rd[I].Enable != B->Rd[I].Enable) { return FALSE; }
  }
  return TRUE;
}

STATIC BOOLEAN ReservedZero (CONST S7P_IRQ_EVIDENCE *E)
{
  UINTN I;
  for (I = 0; I < ARRAY_SIZE (E->ReservedHeader); I++) { if (E->ReservedHeader[I] != 0) { return FALSE; } }
  for (I = 0; I < ARRAY_SIZE (E->ReservedTail); I++) { if (E->ReservedTail[I] != 0) { return FALSE; } }
  for (I = S7pIrqSnapCount; I < 32; I++) { if (E->Before.Value[I] != 0 || E->After.Value[I] != 0) { return FALSE; } }
  if (E->ActionCount > S7P_IRQ_MAX_ACTIONS) { return FALSE; }
  for (I = (UINTN)E->ActionCount; I < S7P_IRQ_MAX_ACTIONS; I++) {
    if (E->Actions[I].Action || E->Actions[I].Intended || E->Actions[I].Readback || E->Actions[I].Result) { return FALSE; }
  }
  return TRUE;
}

EFI_STATUS Stage5ValidateReady (CONST S7P_IRQ_EVIDENCE *E, UINTN Outcome, UINT64 *Passed, UINT64 *Failed)
{
  if (Passed == NULL || Failed == NULL) { return EFI_INVALID_PARAMETER; }
  *Passed = *Failed = 0;
  CHECK (Stage5EvidenceHeaderValid (E, Outcome), S5_CHECK_HEADER);
  CHECK (Stage5EvidenceCanDisplay (E, Outcome) && E->VectorState == 0, S5_CHECK_RETURN_SAFE);
  CHECK (Outcome == S7pIrqReady && E->FirstFailure == S7pIrqNoError && E->Fatal == 0, S5_CHECK_OUTCOME);
  CHECK (E->BrkPassed == 1 && E->AbortPassed == 1 && E->FaultCount == 2, S5_CHECK_SELFTEST);
  CHECK (E->Before.Value[S7pIrqSnapValid] == SNAP_MASK && E->Before.Value[S7pIrqSnapEl] == 1 &&
    E->Before.Value[S7pIrqSnapDaif] == 0x3C0 && E->Before.Value[S7pIrqSnapVbar] == E->PrivateVbar, S5_CHECK_SNAPSHOTS);
  CHECK (E->ScanValidBefore == 1 && ScanValid (&E->ScanBefore), S5_CHECK_SCAN);
  CHECK (E->DirtyMask == 0 && E->ActionCount == 0 && E->PendingAction == 0 && E->Armed == 0 &&
    E->IrqEntries == 0 && E->IarReads == 0 && E->EoiWrites == 0 && E->DirWrites == 0, S5_CHECK_NO_WRITES);
  CHECK (ReservedZero (E), S5_CHECK_RESERVED);
  return EFI_SUCCESS;
}

EFI_STATUS Stage5ValidatePassed (CONST S7P_IRQ_EVIDENCE *E, UINTN Outcome, UINT64 *Passed, UINT64 *Failed)
{
  CONST UINT64 *B, *A;
  UINT64 Delta, Horizon, Seen = 0;
  UINTN I;
  UINT32 Counts[S7pIrqActControlRestore + 1] = {0};
  STATIC CONST UINTN Stable[] = { S7pIrqSnapEl, S7pIrqSnapMpidr, S7pIrqSnapDaif,
    S7pIrqSnapFreq, S7pIrqSnapCval, S7pIrqSnapSre, S7pIrqSnapCtlr, S7pIrqSnapPmr,
    S7pIrqSnapBpr, S7pIrqSnapIgrpen, S7pIrqSnapRpr, S7pIrqSnapGicdPidr,
    S7pIrqSnapGicdTyper, S7pIrqSnapGicdCtlr, S7pIrqSnapBsp, S7pIrqSnapRdTyper,
    S7pIrqSnapRdCtlr, S7pIrqSnapWaker, S7pIrqSnapEnable, S7pIrqSnapConfig,
    S7pIrqSnapPriority, S7pIrqSnapGicdIidr };
  if (Passed == NULL || Failed == NULL) { return EFI_INVALID_PARAMETER; }
  *Passed = *Failed = 0;
  CHECK (Stage5EvidenceHeaderValid (E, Outcome), S5_CHECK_HEADER);
  CHECK (Stage5EvidenceCanDisplay (E, Outcome), S5_CHECK_RETURN_SAFE);
  CHECK (Outcome == S7pIrqPassed && E->FirstFailure == S7pIrqNoError && E->Fatal == 0, S5_CHECK_OUTCOME);
  CHECK (E->BrkPassed == 1 && E->AbortPassed == 1 && E->FaultCount == 2, S5_CHECK_SELFTEST);
  B = E->Before.Value; A = E->After.Value;
  CHECK (B[S7pIrqSnapValid] == SNAP_MASK && A[S7pIrqSnapValid] == SNAP_MASK &&
    B[S7pIrqSnapEl] == 1 && A[S7pIrqSnapEl] == 1, S5_CHECK_SNAPSHOTS);
  CHECK (E->ScanValidBefore == 1 && E->ScanValidAfter == 1 && ScanValid (&E->ScanBefore) &&
    ScanValid (&E->ScanAfter) && SameScan (&E->ScanBefore, &E->ScanAfter), S5_CHECK_SCAN);
  CHECK (E->IrqEntries == 1 && E->IarReads == 1 && E->OwnedCount == 1 && E->UnexpectedCount == 0 &&
    E->SpuriousCount == 0 && E->EoiWrites == 1 && E->DirWrites == 0 && E->IarRaw == S7P_IRQ_PPI &&
    E->EoiCompleted == 1 && E->IrqReturned == 1, S5_CHECK_COUNTS);
  CHECK (E->IrqElr != 0 && (E->IrqElr & 3) == 0 && (E->IrqSpsr & 0xF) == 5 &&
    (E->IrqSpsr & 0x3C0) == 0x340 && E->ReturnSpsr == (E->IrqSpsr | 0x80), S5_CHECK_IRQ_CONTEXT);
  CHECK ((B[S7pIrqSnapTimerCtl] & 1) == 0 && (A[S7pIrqSnapTimerCtl] & 3) == (B[S7pIrqSnapTimerCtl] & 3) &&
    (E->TimerStopCtl & 3) == 2 && (E->IrqTimerCtl & 7) == 5 &&
    (A[S7pIrqSnapEnable] & S7P_IRQ_BIT) == 0 && (A[S7pIrqSnapPending] & S7P_IRQ_BIT) == 0 &&
    (A[S7pIrqSnapActive] & S7P_IRQ_BIT) == 0, S5_CHECK_TIMER);
  Delta = E->IrqTick - E->UnmaskTick; Horizon = E->Deadline - E->UnmaskTick;
  CHECK (E->Frequency == B[S7pIrqSnapFreq] && E->Frequency != 0 &&
    Horizon != 0 && Horizon < HALF_RANGE && Delta < HALF_RANGE && Delta < Horizon &&
    E->Compare - E->UnmaskTick != 0 && E->Compare - E->UnmaskTick < HALF_RANGE &&
    E->IrqTick - E->Compare < HALF_RANGE && E->ReturnTick - E->IrqTick < HALF_RANGE &&
    E->WaitReads <= S7P_IRQ_WAIT_LIMIT && E->StagnantReads < S7P_IRQ_STAGNANT_LIMIT, S5_CHECK_TIME);
  CHECK (E->VectorState == 0 && E->OriginalDaif == 0x3C0 && E->FinalDaif == E->OriginalDaif &&
    E->OriginalVbar != 0 && E->FinalVbar == E->OriginalVbar && B[S7pIrqSnapVbar] == E->PrivateVbar && A[S7pIrqSnapVbar] == E->PrivateVbar,
    S5_CHECK_RESTORED_CONTEXT);
  CHECK (E->CleanupStatus == S7P_IRQ_CLEANUP_VERIFIED && E->DirtyMask == 0 && E->PendingAction == 0 && E->Armed == 0 &&
    (E->RestoreVerifiedMask & RESTORE_REQUIRED) == RESTORE_REQUIRED &&
    (E->RestoreVerifiedMask & ~(RESTORE_REQUIRED | S7P_IRQ_DIRTY_PENDING)) == 0, S5_CHECK_CLEANUP);
  for (I = 0; I < ARRAY_SIZE (Stable); I++) { CHECK (A[Stable[I]] == B[Stable[I]], S5_CHECK_STABLE_STATE); }
  CHECK (E->ActionCount > 0 && E->ActionCount <= S7P_IRQ_MAX_ACTIONS, S5_CHECK_ACTIONS);
  for (I = 0; I < E->ActionCount; I++) {
    UINT64 Action = E->Actions[I].Action;
    CHECK (Action >= S7pIrqActTimerMask && Action <= S7pIrqActControlRestore && E->Actions[I].Result == 1, S5_CHECK_ACTIONS);
    Counts[Action]++; Seen |= 1ULL << Action;
  }
  CHECK (Counts[S7pIrqActIar] == 1 && Counts[S7pIrqActEoi] == 1 && Counts[S7pIrqActIsrStop] == 1 &&
    Counts[S7pIrqActCompare] == 1 && Counts[S7pIrqActTimerArm] == 1 &&
    Counts[S7pIrqActPpiOn] == 2 && Counts[S7pIrqActCpuOn] == 2 && Counts[S7pIrqActDistOn] == 2 &&
    Counts[S7pIrqActPpiOff] == 2 && Counts[S7pIrqActCpuOff] == 2 && Counts[S7pIrqActDistOff] == 2 &&
    Counts[S7pIrqActCompareRestore] == 1 && Counts[S7pIrqActControlRestore] == 1, S5_CHECK_ACTIONS);
  CHECK (((Seen & (1ULL << S7pIrqActPendingClear)) != 0) == ((E->RestoreVerifiedMask & S7P_IRQ_DIRTY_PENDING) != 0), S5_CHECK_ACTIONS);
  CHECK (ReservedZero (E), S5_CHECK_RESERVED);
  return EFI_SUCCESS;
}

VOID Stage5Summarize (volatile S7P_STAGE5_RECORD *R, CONST S7P_IRQ_EVIDENCE *E, UINTN Outcome)
{
  R->SummaryValid = 0; R->DisplaySafe = 0;
  if (!Stage5EvidenceHeaderValid (E, Outcome)) { return; }
  R->EvidenceVersion = E->Version; R->EvidenceOutcome = E->Outcome; R->Reason = E->FirstFailure;
  R->ReturnSafe = E->ReturnSafe; R->DisplaySafe = Stage5EvidenceCanDisplay (E, Outcome);
  R->Frequency = E->Frequency; R->Mpidr = E->Before.Value[S7pIrqSnapMpidr]; R->BspGicr = E->Before.Value[S7pIrqSnapBsp];
  R->IrqEntries = E->IrqEntries; R->IarReads = E->IarReads; R->Intid = E->IarRaw;
  R->OwnedCount = E->OwnedCount; R->UnexpectedCount = E->UnexpectedCount; R->SpuriousCount = E->SpuriousCount;
  R->EoiWrites = E->EoiWrites; R->DirWrites = E->DirWrites; R->Compare = E->Compare; R->Deadline = E->Deadline;
  R->IrqTick = E->IrqTick; R->WaitElapsed = E->ReturnTick - E->UnmaskTick; R->WaitReads = E->WaitReads;
  R->CleanupStatus = E->CleanupStatus; R->DirtyMask = E->DirtyMask; R->RestoreVerifiedMask = E->RestoreVerifiedMask;
  R->PendingAction = E->PendingAction; R->ActionCount = E->ActionCount;
  R->OriginalVbar = E->OriginalVbar; R->FinalVbar = E->FinalVbar; R->OriginalDaif = E->OriginalDaif; R->FinalDaif = E->FinalDaif;
  R->VectorState = E->VectorState; R->BeforeTimerCtl = E->Before.Value[S7pIrqSnapTimerCtl]; R->AfterTimerCtl = E->After.Value[S7pIrqSnapTimerCtl];
  R->BeforeEnable = E->Before.Value[S7pIrqSnapEnable]; R->AfterEnable = E->After.Value[S7pIrqSnapEnable];
  R->AfterPending = E->After.Value[S7pIrqSnapPending]; R->AfterActive = E->After.Value[S7pIrqSnapActive];
  R->SummaryValid = 1;
}
