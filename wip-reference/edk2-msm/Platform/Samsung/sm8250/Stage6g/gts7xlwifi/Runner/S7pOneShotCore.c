/** @file BSP-only, bounded, single timer IRQ; no architectural protocols.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pOneShotInternal.h"
#include "S7pCpuPrepare.h"

#define GD 0x17A00000ULL
#define GR 0x17A60000ULL
#define GR_END 0x17B60000ULL
#define SGI (GR + 0x10000ULL)
#define EN (SGI + 0x100ULL)
#define DIS (SGI + 0x180ULL)
#define PEND (SGI + 0x200ULL)
#define CLEAR (SGI + 0x280ULL)
#define ACTIVE (SGI + 0x300ULL)
#define CFG (SGI + 0xC04ULL)
#define PRIORITY (SGI + 0x400ULL + S7P_IRQ_PPI)
#define SNAP_ALL ((1ULL << S7pIrqSnapValid) - 1)

S7P_IRQ_EVIDENCE *S7pIrqEvidence;
S7P_IRQ_ACCESS S7pIrqAccessState;
UINT64 S7pIrqInHandler, S7pIrqKeepVector;
STATIC BOOLEAN mReady, mRunAttempted, mBusy;
STATIC BOOLEAN mHandoffMode, mHandoffUsed;
STATIC BOOLEAN mPreparationHeld, mPreparationSealed;
STATIC UINTN mPreparationOperation;
STATIC UINTN HandoffBody (VOID);
#ifdef S7P_IRQ_HOST_TEST
extern S7P_TIMER_HANDOFF S7pHostHandoffRecord;
#define HANDOFF_RECORD (&S7pHostHandoffRecord)
#else
#define HANDOFF_RECORD ((S7P_TIMER_HANDOFF *)(UINTN)S7P_HANDOFF_ADDRESS)
#endif

STATIC VOID Barrier (VOID)
{
#ifndef S7P_IRQ_HOST_TEST
  __asm__ __volatile__ ("dsb sy\n\tisb" ::: "memory");
#else
  __asm__ __volatile__ ("" ::: "memory");
#endif
}
STATIC VOID Zero (VOID *P, UINTN Size)
{
  volatile UINT8 *B = P;
  while (Size-- != 0) { *B++ = 0; }
}
STATIC VOID Fail (UINT64 Why)
{
  if (S7pIrqEvidence->FirstFailure == 0) { S7pIrqEvidence->FirstFailure = Why; }
}
STATIC BOOLEAN Read (UINT64 Op, UINT64 Address, UINT64 *V)
{
  if (!S7pIrqAccess (Op, Address, V)) { Fail (S7pIrqReadFault); return FALSE; }
  return TRUE;
}
STATIC BOOLEAN Load (UINT64 Address, UINT64 *V) { return Read (IrqOpLoad32, Address, V); }
STATIC BOOLEAN Count (UINT64 *V) { return Read (IrqOpCount, 0, V); }

STATIC BOOLEAN Elapsed (UINT64 Now, UINT64 Start, UINT64 *Delta)
{
  *Delta = Now - Start;
  return *Delta < (1ULL << 63);
}

// Caller has validated frequency <=1GHz. Every poll also has a total read cap.
STATIC BOOLEAN Poll32 (UINT64 Address, UINT64 Mask, UINT64 Want, UINT64 *Last)
{
  UINT64 Start, Previous, Now, Delta, I, Stagnant = 0;
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  if (!Count (&Start)) { return FALSE; }
  Previous = Start;
  for (I = 0; I < S7P_IRQ_POLL_LIMIT; I++) {
    E->PollReads++;
    if (!Load (Address, Last)) { return FALSE; }
    if ((*Last & Mask) == Want) { return TRUE; }
    if (!Count (&Now) || !Elapsed (Now, Start, &Delta)) { Fail (S7pIrqCounter); return FALSE; }
    Stagnant = Now == Previous ? Stagnant + 1 : 0; Previous = Now;
    if (Stagnant >= S7P_IRQ_STAGNANT_LIMIT || Delta >= (E->Frequency + 49) / 50) {
      Fail (S7pIrqBound); return FALSE;
    }
  }
  Fail (S7pIrqBound); return FALSE;
}

STATIC S7P_IRQ_ACTION *Begin (UINT64 Action, UINT64 Value, UINT64 Dirty)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  S7P_IRQ_ACTION *A;
  if (E->ActionCount >= S7P_IRQ_MAX_ACTIONS) { Fail (S7pIrqBound); return NULL; }
  A = &E->Actions[E->ActionCount++];
  A->Action = Action; A->Intended = Value; A->Readback = 0; A->Result = 0;
  E->PendingAction = Action;
  E->DirtyMask |= Dirty;
  E->RestoreVerifiedMask &= ~Dirty;
  Barrier ();
  return A;
}

STATIC BOOLEAN Change (UINT64 Action, UINT64 Op, UINT64 Address, UINT64 Value,
                       UINT64 ReadOp, UINT64 ReadAddress, UINT64 Mask,
                       UINT64 Expected, UINT64 Dirty)
{
  S7P_IRQ_ACTION *A = Begin (Action, Value, Dirty);
  UINT64 V = Value, Last = 0;
  BOOLEAN Ok;
  if (A == NULL) { return FALSE; }
  Ok = S7pIrqAccess (Op, Address, &V);
  Barrier ();
  if (Ok && (Address == DIS || Address == GD)) {
    Ok = Poll32 (Address == GD ? GD : GR, Address == GD ? (1ULL << 31) : 8, 0, &Last);
  }
  if (Ok) { Ok = S7pIrqAccess (ReadOp, ReadAddress, &Last) && ((Last & Mask) == Expected); }
  A->Readback = Last; A->Result = Ok ? 1 : 2;
  if (!Ok) { Fail (S7pIrqReadback); }
  else { S7pIrqEvidence->PendingAction = 0; }
  return Ok;
}

STATIC BOOLEAN Timer (UINT64 Value, UINT64 Action)
{
  return Change (Action, IrqOpSetTimer, 0, Value, IrqOpTimerCtl, 0, 3, Value, S7P_IRQ_DIRTY_TIMER);
}
STATIC BOOLEAN Ppi (BOOLEAN Enable)
{
  return Change (Enable ? S7pIrqActPpiOn : S7pIrqActPpiOff, IrqOpStore32,
                 Enable ? EN : DIS, S7P_IRQ_BIT, IrqOpLoad32, EN,
                 S7P_IRQ_BIT, Enable ? S7P_IRQ_BIT : 0, S7P_IRQ_DIRTY_PPI);
}
STATIC BOOLEAN CpuGroup (BOOLEAN Enable)
{
  return Change (Enable ? S7pIrqActCpuOn : S7pIrqActCpuOff, IrqOpSetGroup, 0,
                 Enable ? 1 : 0, IrqOpIgrpen, 0, MAX_UINT64,
                 Enable ? 1 : 0, S7P_IRQ_DIRTY_CPU);
}
STATIC BOOLEAN DistGroup (BOOLEAN Enable)
{
  UINT64 Current = 0;
  // Do not overwrite a changed security/affinity/group view during either
  // setup or cleanup. A successful earlier snapshot is not a write permit.
  if (!Poll32 (GD, 1ULL << 31, 0, &Current) || (Current & ~2ULL) != 0x10) {
    Fail (S7pIrqReadback); return FALSE;
  }
  return Change (Enable ? S7pIrqActDistOn : S7pIrqActDistOff, IrqOpStore32, GD,
                 (Current & ~2ULL) | (Enable ? 2 : 0), IrqOpLoad32, GD, MAX_UINT64,
                 Enable ? 0x12 : 0x10, S7P_IRQ_DIRTY_DIST);
}

STATIC BOOLEAN Snapshot (S7P_IRQ_SNAPSHOT *S)
{
  STATIC CONST UINT64 Ops[14] = {
    IrqOpEl, IrqOpMpidr, IrqOpDaif, IrqOpVbar, IrqOpFreq, IrqOpCount,
    IrqOpTimerCtl, IrqOpCval, IrqOpSre, IrqOpCtlr, IrqOpPmr, IrqOpBpr,
    IrqOpIgrpen, IrqOpRpr
  };
  STATIC CONST UINT64 Address[13] = {
    GD+0xFFE8, GD+4, GD, GR, GR+8, GR, GR+0x14,
    EN, PEND, ACTIVE, CFG, PRIORITY, GD+8
  };
  UINTN I;
  Zero (S, sizeof (*S));
  for (I = 0; I < 14; I++) {
    if (!Read (Ops[I], 0, &S->Value[I])) { return FALSE; }
    S->Value[S7pIrqSnapValid] |= 1ULL << I;
  }
  for (I = 0; I < 13; I++) {
    UINTN Index = I + 14;
    if (Index == S7pIrqSnapBsp) { S->Value[Index] = GR; }
    else if (!Read (Index == S7pIrqSnapRdTyper ? IrqOpLoad64 :
                    Index == S7pIrqSnapPriority ? IrqOpLoad8 : IrqOpLoad32,
                    Address[I], &S->Value[Index])) { return FALSE; }
    S->Value[S7pIrqSnapValid] |= 1ULL << Index;
  }
  return TRUE;
}

BOOLEAN S7pIrqAdmitSnapshot (CONST S7P_IRQ_SNAPSHOT *S)
{
  CONST UINT64 *V;
  UINT64 C, P, Arch;
  if (S == NULL) { return FALSE; }
  V = S->Value; C = V[S7pIrqSnapCtlr]; P = V[S7pIrqSnapPriority];
  Arch = (V[S7pIrqSnapGicdPidr] >> 4) & 15;
  return V[S7pIrqSnapValid] == SNAP_ALL && V[S7pIrqSnapEl] == 1 &&
    (V[S7pIrqSnapMpidr] & 0xFF00FFFFFFULL) == 0 &&
    V[S7pIrqSnapDaif] == 0x3C0 && V[S7pIrqSnapVbar] != 0 &&
    (V[S7pIrqSnapVbar] & 0x7FF) == 0 &&
    V[S7pIrqSnapFreq] != 0 && V[S7pIrqSnapFreq] <= 1000000000ULL &&
    (V[S7pIrqSnapTimerCtl] & ~7ULL) == 0 && (V[S7pIrqSnapTimerCtl] & 1) == 0 &&
    (V[S7pIrqSnapSre] & 1) == 1 && (C & 3) == 0 && ((C >> 8) & 7) == 4 &&
    ((C >> 11) & 7) <= 1 && (C >> 16) == 0 &&
    V[S7pIrqSnapPmr] == 0xF0 && V[S7pIrqSnapBpr] == 3 &&
    V[S7pIrqSnapIgrpen] == 0 && V[S7pIrqSnapRpr] == 0xFF &&
    (Arch == 3 || Arch == 4) && (V[S7pIrqSnapGicdTyper] & (1ULL << 8)) == 0 &&
    (V[S7pIrqSnapGicdTyper] & (1ULL << 10)) != 0 &&
    V[S7pIrqSnapGicdCtlr] == 0x10 && V[S7pIrqSnapBsp] == GR &&
    (V[S7pIrqSnapRdTyper] >> 32) == 0 &&
    (V[S7pIrqSnapRdCtlr] & 9) == 0 && (V[S7pIrqSnapWaker] & 6) == 0 &&
    V[S7pIrqSnapEnable] == 0 &&
    (V[S7pIrqSnapPending] & S7P_IRQ_BIT) == 0 &&
    (V[S7pIrqSnapActive] & S7P_IRQ_BIT) == 0 &&
    (V[S7pIrqSnapConfig] & (1ULL << 23)) == 0 && P <= 0xD0 && (P & 15) == 0;
}

STATIC BOOLEAN Scan (S7P_IRQ_SCAN *S, BOOLEAN OwnEnabled)
{
  UINT64 T, V, Base = GR, Step;
  UINTN I, J, Words;
  Zero (S, sizeof (*S));
  if (!Load (GD+4, &T) || (T & (1ULL << 8)) != 0) { Fail (S7pIrqTopology); return FALSE; }
  Words = (UINTN)(T & 31) + 1;
  // INTIDs 1020..1023 are special, not implemented distributor sources.
  if (Words > S7P_IRQ_MAX_SPI_WORDS) { Fail (S7pIrqTopology); return FALSE; }
  S->SpiWords = (UINT32)Words;
  for (I = 1; I < Words; I++) {
    if (!Load (GD+0x100+4*I, &V)) { return FALSE; }
    S->SpiEnable[I] = (UINT32)V;
    if (V != 0) { Fail (S7pIrqOtherEnabled); return FALSE; }
  }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    S7P_IRQ_RD *R = &S->Rd[I];
    if (Base > GR_END-0x20000) { Fail (S7pIrqTopology); return FALSE; }
    R->Base = Base;
    if (!Read (IrqOpLoad64, Base+8, &R->Typer) ||
        !Load (Base, &R->Control) || !Load (Base+0x10100, &R->Enable)) { return FALSE; }
    S->FrameCount = (UINT32)I + 1;
    Step = (R->Typer & 2) ? 0x40000 : 0x20000;
    if (Step > GR_END-Base || (I == 0 && (R->Typer >> 32) != 0)) { Fail (S7pIrqTopology); return FALSE; }
    for (J = 0; J < I; J++) {
      if ((S->Rd[J].Typer >> 32) == (R->Typer >> 32)) { Fail (S7pIrqTopology); return FALSE; }
    }
    if ((R->Control & 1) != 0) { Fail (S7pIrqLpiEnabled); return FALSE; }
    if ((R->Control & 8) != 0) { Fail (S7pIrqReadback); return FALSE; }
    if (R->Enable != ((I == 0 && OwnEnabled) ? S7P_IRQ_BIT : 0)) { Fail (S7pIrqOtherEnabled); return FALSE; }
    if ((R->Typer & 16) != 0) { return TRUE; }
    Base += Step;
  }
  Fail (S7pIrqTopology); return FALSE;
}

STATIC BOOLEAN SameScan (CONST S7P_IRQ_SCAN *A, CONST S7P_IRQ_SCAN *B)
{
  UINTN I;
  if (A->SpiWords != B->SpiWords || A->FrameCount != B->FrameCount) { return FALSE; }
  for (I = 0; I < S7P_IRQ_MAX_SPI_WORDS; I++) {
    if (A->SpiEnable[I] != B->SpiEnable[I]) { return FALSE; }
  }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    if (A->Rd[I].Base != B->Rd[I].Base || A->Rd[I].Typer != B->Rd[I].Typer ||
        A->Rd[I].Control != B->Rd[I].Control || A->Rd[I].Enable != B->Rd[I].Enable) { return FALSE; }
  }
  return TRUE;
}

STATIC BOOLEAN SameSnapshot (CONST S7P_IRQ_SNAPSHOT *A, CONST S7P_IRQ_SNAPSHOT *B)
{
  UINTN I;
  for (I = 0; I < S7pIrqSnapValid; I++) {
    UINT64 Diff;
    if (I == S7pIrqSnapVbar || I == S7pIrqSnapCounter) { continue; }
    Diff = A->Value[I] ^ B->Value[I];
    if (I == S7pIrqSnapTimerCtl) { Diff &= 3; }
    if (I == S7pIrqSnapPending || I == S7pIrqSnapActive) { Diff &= S7P_IRQ_BIT; }
    if (Diff != 0) { return FALSE; }
  }
  return TRUE;
}

STATIC BOOLEAN CounterReady (VOID)
{
  UINT64 A, B, Delta, I;
  if (!Count (&A)) { return FALSE; }
  for (I = 0; I < S7P_IRQ_STAGNANT_LIMIT; I++) {
    if (!Count (&B)) { return FALSE; }
    if (!Elapsed (B, A, &Delta)) { Fail (S7pIrqCounter); return FALSE; }
    if (Delta != 0) { return TRUE; }
  }
  Fail (S7pIrqCounter); return FALSE;
}

STATIC BOOLEAN SelfTests (VOID)
{
  UINT64 V = 0, Old;
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  Old = E->FaultCount;
  if (S7pIrqAccess (IrqOpBrk, 0, &V) || E->FaultCount != Old+1 || E->FaultEsr != 0xF2007355ULL) { return FALSE; }
  E->BrkPassed = 1;
  Old = E->FaultCount;
  if (S7pIrqAccess (IrqOpUnmapped, 0x40000000ULL, &V) || E->FaultCount != Old+1 ||
      E->FaultFar != 0x40000000ULL || (E->FaultEsr & 63) < 4 || (E->FaultEsr & 63) > 7) { return FALSE; }
  E->AbortPassed = 1;
  return TRUE;
}

// Sanitize only a RAM copy; the frozen IRQ gate and hardware are untouched.
STATIC BOOLEAN HandoffInitial (CONST S7P_IRQ_SNAPSHOT *S)
{
  S7P_IRQ_SNAPSHOT Copy;
  UINT64 Delta;
  if (S->Value[S7pIrqSnapValid] != SNAP_ALL ||
      S->Value[S7pIrqSnapTimerCtl] != 5 ||
      (S->Value[S7pIrqSnapPending] & S7P_IRQ_BIT) == 0 ||
      S->Value[S7pIrqSnapActive] != 0 ||
      !Elapsed (S->Value[S7pIrqSnapCounter], S->Value[S7pIrqSnapCval], &Delta)) { return FALSE; }
  Copy = *S;
  Copy.Value[S7pIrqSnapTimerCtl] &= ~1ULL;
  Copy.Value[S7pIrqSnapPending] &= ~((UINT64)S7P_IRQ_BIT);
  return S7pIrqAdmitSnapshot (&Copy);
}

// Counter, output status and pending state are observations, not restore images.
STATIC BOOLEAN HandoffConfig (CONST S7P_IRQ_SNAPSHOT *Initial,
                             CONST S7P_IRQ_SNAPSHOT *Current, UINT64 LowCtl)
{
  UINTN I;
  if (Current->Value[S7pIrqSnapValid] != SNAP_ALL ||
      (Current->Value[S7pIrqSnapTimerCtl] & ~7ULL) != 0 ||
      (Current->Value[S7pIrqSnapTimerCtl] & 3) != LowCtl ||
      Current->Value[S7pIrqSnapActive] != 0) { return FALSE; }
  for (I = 0; I < S7pIrqSnapValid; I++) {
    if (I == S7pIrqSnapCounter || I == S7pIrqSnapTimerCtl || I == S7pIrqSnapPending) { continue; }
    if (Initial->Value[I] != Current->Value[I]) { return FALSE; }
  }
  return TRUE;
}

STATIC BOOLEAN HandoffNoIrq (VOID)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  return E->IrqEntries == 0 && E->IarReads == 0 && E->OwnedCount == 0 &&
    E->UnexpectedCount == 0 && E->SpuriousCount == 0 && E->EoiWrites == 0 &&
    E->DirWrites == 0 && E->Armed == 0 && E->Fatal == 0;
}

// Observation timeout is inconclusive. Access/counter failures remain errors.
STATIC BOOLEAN HandoffObserve (BOOLEAN WantPending)
{
  S7P_TIMER_HANDOFF *H = HANDOFF_RECORD;
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  UINT64 Start, Previous, Now, Delta, Pending, Active, I, Stagnant = 0;
  UINT64 *Reads = WantPending ? &H->ReassertReads : &H->ClearReads;
  UINT64 *Seen = WantPending ? &H->ReassertSeen : &H->ClearSeen;
  UINT64 TimeoutFlag = WantPending ? S7P_HF_REASSERT_TIMED_OUT : S7P_HF_CLEAR_TIMED_OUT;
  if (!Count (&Start)) { return FALSE; }
  Previous = Start;
  for (I = 0; I < S7P_IRQ_POLL_LIMIT; I++) {
    (*Reads)++; E->PollReads++;
    if (!Load (PEND, &Pending) || !Load (ACTIVE, &Active)) { return FALSE; }
    if (WantPending) { H->FinalPending = Pending; }
    else { H->StopPending = Pending; }
    if (Active != 0 || !HandoffNoIrq ()) { Fail (S7pIrqUnexpected); return FALSE; }
    if (!Count (&Now) || !Elapsed (Now, Start, &Delta)) { Fail (S7pIrqCounter); return FALSE; }
    if (Delta >= H->BudgetTicks) { H->Flags |= TimeoutFlag; return TRUE; }
    if (((Pending & S7P_IRQ_BIT) != 0) == WantPending) { *Seen = 1; return TRUE; }
    Stagnant = Now == Previous ? Stagnant + 1 : 0; Previous = Now;
    E->StagnantReads = Stagnant;
    if (Stagnant >= S7P_IRQ_STAGNANT_LIMIT) { Fail (S7pIrqCounter); return FALSE; }
  }
  H->Flags |= TimeoutFlag; return TRUE;
}

STATIC UINTN HandoffBody (VOID)
{
  S7P_TIMER_HANDOFF *H = HANDOFF_RECORD;
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  S7P_IRQ_SNAPSHOT Fresh;
  S7P_IRQ_SCAN Current;
  UINT64 Delta, LowCtl;
  BOOLEAN StopOk, RestoreOk, ConfigOk;
  if (mPreparationOperation != 0) {
    // Existing initial image is immutable; only a fresh read proof can authorize
    // validation/rollback. Validation never treats disabled ISTATUS as a gate.
    if (!mPreparationHeld || !Snapshot (&Fresh) ||
        !HandoffConfig (&E->Before, &Fresh, 2) || !S7pIrqAdmitSnapshot (&Fresh) ||
        !Scan (&Current, FALSE) || !SameScan (&Current, &E->ScanBefore) ||
        !Snapshot (&Fresh) || !HandoffConfig (&E->Before, &Fresh, 2) ||
        !S7pIrqAdmitSnapshot (&Fresh) || !HandoffNoIrq ()) {
      Fail (S7pIrqAdmission);
      S7pIrqKeepVector=1; H->Outcome=S7pHandoffRestoreIncomplete;
      H->FirstFailure=E->FirstFailure; E->Outcome=H->Outcome;
      E->CleanupStatus=S7P_IRQ_CLEANUP_INCOMPLETE;
      return H->Outcome;
    }
    if (mPreparationOperation == 1) {
      E->After=Fresh; E->ScanAfter=Current; E->ScanValidAfter=1;
      H->FinalCtl=Fresh.Value[S7pIrqSnapTimerCtl];
      H->FinalCval=Fresh.Value[S7pIrqSnapCval];
      H->FinalPending=Fresh.Value[S7pIrqSnapPending];
      H->FinalCounter=Fresh.Value[S7pIrqSnapCounter];
      return S7pHandoffSourceVerified;
    }
    goto RestoreInitial;
  }
  H->Stage = S7pHandoffInitial;
  if (!SelfTests () || !Snapshot (&E->Before)) { goto Reject; }
  H->Flags |= S7P_HF_INITIAL_VALID;
  H->InitialCtl = E->Before.Value[S7pIrqSnapTimerCtl];
  H->InitialCval = E->Before.Value[S7pIrqSnapCval];
  H->InitialPending = E->Before.Value[S7pIrqSnapPending];
  H->InitialCounter = E->Before.Value[S7pIrqSnapCounter];
  if (!HandoffInitial (&E->Before)) { Fail (S7pIrqAdmission); goto Reject; }
  E->Frequency = E->Before.Value[S7pIrqSnapFreq];
  H->BudgetTicks = (E->Frequency + 49) / 50;
  if (!CounterReady () || !Scan (&E->ScanBefore, FALSE)) { goto Reject; }
  E->ScanValidBefore = 1; H->Flags |= S7P_HF_INITIAL_SCAN;
  H->Stage = S7pHandoffFresh;
  if (!Snapshot (&Fresh) || !HandoffInitial (&Fresh) ||
      !HandoffConfig (&E->Before, &Fresh, 1) ||
      !Elapsed (Fresh.Value[S7pIrqSnapCounter], H->InitialCounter, &Delta) || Delta == 0 ||
      !Scan (&Current, FALSE) || !SameScan (&Current, &E->ScanBefore)) {
    Fail (S7pIrqAdmission); goto Reject;
  }
  H->Flags |= S7P_HF_FRESH_VERIFIED;
  // Recheck local gates after the potentially longer full topology scan.
  if (!Snapshot (&Fresh) || !HandoffInitial (&Fresh) ||
      !HandoffConfig (&E->Before, &Fresh, 1)) { Fail (S7pIrqAdmission); goto Reject; }
  H->Stage = S7pHandoffStopping;
  if (!Count (&H->StopStart)) { goto Reject; }
  H->Flags |= S7P_HF_WRITE_ATTEMPTED;
  // Begin() marks dirty before the precise write trampoline is entered.
  StopOk = Timer (2, S7pIrqActTimerMask);
  if (StopOk) { H->Flags |= S7P_HF_STOP_READBACK; }
  if (StopOk && Snapshot (&H->StoppedSnapshot)) {
    H->Flags |= S7P_HF_STOP_VALID;
    H->StopCtl = H->StoppedSnapshot.Value[S7pIrqSnapTimerCtl];
    H->StopCval = H->StoppedSnapshot.Value[S7pIrqSnapCval];
    H->StopPending = H->StoppedSnapshot.Value[S7pIrqSnapPending];
    if (!HandoffConfig (&E->Before, &H->StoppedSnapshot, 2)) {
      Fail (S7pIrqReadback); StopOk = FALSE;
    }
  } else { StopOk = FALSE; }
  H->Stage = S7pHandoffObservingClear;
  if (StopOk) { HandoffObserve (FALSE); }
  Count (&H->StopEnd);
  if (StopOk && H->ClearSeen == 1 && E->FirstFailure == 0 &&
      Snapshot (&E->After) && HandoffConfig (&E->Before, &E->After, 2) &&
      S7pIrqAdmitSnapshot (&E->After) && Scan (&E->ScanAfter, FALSE) &&
      SameScan (&E->ScanBefore, &E->ScanAfter) && Snapshot (&Fresh) &&
      HandoffConfig (&E->Before, &Fresh, 2) && S7pIrqAdmitSnapshot (&Fresh) &&
      HandoffNoIrq ()) {
    E->After=Fresh; E->ScanValidAfter=1;
    H->FinalCtl=Fresh.Value[S7pIrqSnapTimerCtl];
    H->FinalCval=Fresh.Value[S7pIrqSnapCval];
    H->FinalPending=Fresh.Value[S7pIrqSnapPending];
    H->FinalCounter=Fresh.Value[S7pIrqSnapCounter];
    H->Flags|=S7P_HF_FINAL_VALID|S7P_HF_FINAL_SCAN|S7P_HF_SOURCE_HELD;
    H->Reserved[0]=1; mPreparationHeld=TRUE;
    H->Stage=S7pHandoffComplete; H->Outcome=S7pHandoffSourceVerified;
    E->Outcome=H->Outcome; E->CleanupStatus=0; S7pIrqKeepVector=0;
    return H->Outcome;
  }
RestoreInitial:
  // Restore only before publication. No CVAL/GIC/IAR/EOIR/DIR writes occur.
  H->Stage = S7pHandoffRestoring;
  Count (&H->RestoreStart); E->CleanupStart = H->RestoreStart;
  LowCtl = H->InitialCtl & 3;
  RestoreOk = Timer (LowCtl, S7pIrqActControlRestore);
  if (RestoreOk) { H->Flags |= S7P_HF_RESTORE_READBACK; }
  H->Stage = S7pHandoffObservingReassert;
  if (RestoreOk) { HandoffObserve (TRUE); }
  ConfigOk = Snapshot (&E->After);
  if (ConfigOk) {
    H->Flags |= S7P_HF_FINAL_VALID;
    H->FinalCtl = E->After.Value[S7pIrqSnapTimerCtl];
    H->FinalCval = E->After.Value[S7pIrqSnapCval];
    H->FinalPending = E->After.Value[S7pIrqSnapPending];
    H->FinalCounter = E->After.Value[S7pIrqSnapCounter];
    ConfigOk = HandoffConfig (&E->Before, &E->After, LowCtl);
  }
  if (Scan (&E->ScanAfter, FALSE) && SameScan (&E->ScanBefore, &E->ScanAfter)) {
    E->ScanValidAfter = 1; H->Flags |= S7P_HF_FINAL_SCAN;
  } else { ConfigOk = FALSE; }
  ConfigOk = ConfigOk && RestoreOk && HandoffNoIrq ();
  Count (&H->RestoreEnd); E->CleanupEnd = H->RestoreEnd;
  if (ConfigOk) {
    mPreparationHeld=FALSE; H->Reserved[0]=0; H->Flags&=~S7P_HF_SOURCE_HELD;
    if (mPreparationOperation==2) { H->Flags|=S7P_HF_ROLLED_BACK; }
    H->RestoreVerified = 1; H->Flags |= S7P_HF_CONFIG_VERIFIED;
    E->RestoreVerifiedMask = E->DirtyMask; E->DirtyMask = 0;
    E->CleanupStatus = S7P_IRQ_CLEANUP_VERIFIED; S7pIrqKeepVector = 0;
    if (!Elapsed (H->FinalCounter, H->InitialCounter, &Delta) || Delta == 0) { Fail (S7pIrqCounter); }
    H->Outcome = E->FirstFailure != 0 ? S7pHandoffFailedRestored :
      H->ClearSeen == 1 && H->ReassertSeen == 1 && (H->FinalCtl & 7) == 5 &&
      Elapsed (H->FinalCounter, H->FinalCval, &Delta) ?
      S7pHandoffFailedRestored : S7pHandoffInconclusive;
  } else {
    Fail (S7pIrqRestore); E->CleanupStatus = S7P_IRQ_CLEANUP_INCOMPLETE;
    S7pIrqKeepVector = 1; H->Outcome = S7pHandoffRestoreIncomplete;
  }
  H->Stage = S7pHandoffComplete;
  H->FirstFailure = E->FirstFailure; E->Outcome = H->Outcome;
  return H->Outcome;
Reject:
  if (E->FirstFailure == 0) { Fail (S7pIrqAdmission); }
  H->Outcome = S7pHandoffRejected; H->FirstFailure = E->FirstFailure;
  E->Outcome = H->Outcome; S7pIrqKeepVector = 0;
  return H->Outcome;
}

STATIC BOOLEAN Restore (VOID)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  UINT64 Last = 0, V, Dirty = E->DirtyMask;
  BOOLEAN Ok = TRUE, SourceStopped = TRUE;
  Count (&E->CleanupStart);
  if ((Dirty & S7P_IRQ_DIRTY_TIMER) != 0) { SourceStopped = Timer (2, S7pIrqActTimerMask); Ok &= SourceStopped; }
  if ((Dirty & S7P_IRQ_DIRTY_PPI) != 0) { Ok &= Ppi (FALSE); }
  if ((Dirty & (S7P_IRQ_DIRTY_TIMER | S7P_IRQ_DIRTY_PPI)) != 0) {
    if (!Load (ACTIVE, &V) || (V & S7P_IRQ_BIT) != 0 ||
        (E->IarReads != 0 && E->IarRaw == 27 && E->EoiCompleted != 1)) { Ok = FALSE; }
    if (!Load (PEND, &Last)) { Ok = FALSE; }
    else if ((Last & S7P_IRQ_BIT) != 0) {
      if (SourceStopped && E->TimerMayHaveFired != 0) {
        Ok &= Change (S7pIrqActPendingClear, IrqOpStore32, CLEAR, S7P_IRQ_BIT,
                       IrqOpLoad32, PEND, S7P_IRQ_BIT, 0, S7P_IRQ_DIRTY_PENDING);
      } else { Ok = FALSE; }
    }
  }
  if ((Dirty & S7P_IRQ_DIRTY_CPU) != 0) { Ok &= CpuGroup (FALSE); }
  if ((Dirty & S7P_IRQ_DIRTY_DIST) != 0) { Ok &= DistGroup (FALSE); }
  if (SourceStopped && (Dirty & S7P_IRQ_DIRTY_CVAL) != 0) {
    Ok &= Change (S7pIrqActCompareRestore, IrqOpSetCval, 0,
                   E->Before.Value[S7pIrqSnapCval], IrqOpCval, 0, MAX_UINT64,
                   E->Before.Value[S7pIrqSnapCval], S7P_IRQ_DIRTY_CVAL);
  }
  if (SourceStopped && (Dirty & S7P_IRQ_DIRTY_TIMER) != 0) {
    Ok &= Timer (E->Before.Value[S7pIrqSnapTimerCtl] & 3, S7pIrqActControlRestore);
  }
  if (!Snapshot (&E->After) || !S7pIrqAdmitSnapshot (&E->After)) { Ok = FALSE; }
  if (!Scan (&E->ScanAfter, FALSE) || !SameScan (&E->ScanBefore, &E->ScanAfter)) { Ok = FALSE; }
  else { E->ScanValidAfter = 1; }
  // Private VBAR and live counter differ intentionally until the assembly epilogue.
  for (V = 0; V < S7pIrqSnapValid; V++) {
    if (V == S7pIrqSnapVbar || V == S7pIrqSnapCounter || V == S7pIrqSnapPending ||
        V == S7pIrqSnapActive) { continue; }
    Last = E->Before.Value[V] ^ E->After.Value[V];
    if (V == S7pIrqSnapTimerCtl) { Last &= 3; }
    if (Last != 0) { Ok = FALSE; }
  }
  if (E->IarReads != E->EoiWrites + E->SpuriousCount || E->DirWrites != 0) { Ok = FALSE; }
  Count (&E->CleanupEnd);
  if (Ok) { E->RestoreVerifiedMask = E->DirtyMask; E->DirtyMask = 0; E->CleanupStatus = 1; }
  else { E->CleanupStatus = 2; Fail (S7pIrqRestore); }
  S7pIrqKeepVector = Ok ? 0 : 1;
  return Ok;
}

UINTN S7pIrqBody (UINTN Mode)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  UINT64 Now, Delta, Delay, Budget, V;
  S7P_IRQ_SCAN Current;
  BOOLEAN Ok;
  if (mHandoffMode) { return HandoffBody (); }
  if (Mode == 0) {
    if (!SelfTests () || !Snapshot (&E->Before) || !S7pIrqAdmitSnapshot (&E->Before)) {
      Fail (S7pIrqAdmission); E->Outcome = S7pIrqRejected; return E->Outcome;
    }
    E->Frequency = E->Before.Value[S7pIrqSnapFreq];
    if (!CounterReady () || !Scan (&E->ScanBefore, FALSE)) { E->Outcome = S7pIrqRejected; return E->Outcome; }
    E->ScanValidBefore = 1; mReady = TRUE; E->Outcome = S7pIrqReady; return E->Outcome;
  }
  if (Mode == 2) { Ok = Restore (); goto Finished; }
  // Reject before writing if anything changed since Prepare.
  if (!Snapshot (&E->After) || !S7pIrqAdmitSnapshot (&E->After) ||
      !SameSnapshot (&E->Before, &E->After) ||
      !Scan (&Current, FALSE) || !SameScan (&Current, &E->ScanBefore)) {
    Fail (S7pIrqAdmission); E->Outcome = S7pIrqRejected;
    E->CleanupStatus = 1; S7pIrqKeepVector = 0; return E->Outcome;
  }
  if (!Timer (2, S7pIrqActTimerMask) || !Ppi (TRUE) || !Ppi (FALSE) ||
      !CpuGroup (TRUE) || !CpuGroup (FALSE) || !Scan (&Current, FALSE) ||
      !SameScan (&Current, &E->ScanBefore) || !DistGroup (TRUE) || !DistGroup (FALSE)) { goto Cleanup; }
  if (!Scan (&Current, FALSE) || !SameScan (&Current, &E->ScanBefore)) { Fail (S7pIrqAdmission); goto Cleanup; }
  if (!Ppi (TRUE) || !Scan (&Current, TRUE) || !DistGroup (TRUE) || !CpuGroup (TRUE)) { goto Cleanup; }
  if (!Count (&E->StartTick)) { goto Cleanup; }
  Delay = (E->Frequency + 99) / 100;
  Budget = (E->Frequency + 9) / 10;
  E->Compare = E->StartTick + Delay; E->Deadline = E->StartTick + Budget;
  if (!Change (S7pIrqActCompare, IrqOpSetCval, 0, E->Compare, IrqOpCval, 0,
               MAX_UINT64, E->Compare, S7P_IRQ_DIRTY_CVAL)) { goto Cleanup; }
  E->Armed = 1;
  // Potentially asserted from this point onward, even if the write faults.
  E->TimerMayHaveFired = 1;
  if (!Timer (1, S7pIrqActTimerArm)) { goto Cleanup; }
  if (!Count (&Now) || !Elapsed (Now, E->StartTick, &Delta) || Delta >= Delay) {
    Fail (S7pIrqEarlyIrq); goto Cleanup;
  }
  V = S7pIrqWait (); // Returns with I masked, including timeout race resolution.
  if (V != 0) { Fail (V); }
  if (E->IrqEntries != 1 || E->IarReads != 1 || E->OwnedCount != 1 || E->EoiWrites != 1 ||
      E->EoiCompleted != 1 || E->UnexpectedCount != 0 || E->SpuriousCount != 0 || E->DirWrites != 0) {
    Fail (S7pIrqAckFailure);
  }
Cleanup:
  E->Armed = 0;
  Ok = Restore ();
Finished:
  E->Outcome = !Ok ? S7pIrqCleanupFailed : E->FirstFailure == 0 ? S7pIrqPassed : S7pIrqFailedRestored;
  return E->Outcome;
}

BOOLEAN S7pIrqAcceptFault (CONST S7P_IRQ_ACCESS *A, UINT64 Esr, UINT64 Far, CONST S7P_IRQ_FRAME *F)
{
  UINT64 Dfsc, Iss, Write;
  if (A == NULL || F == NULL || A->Active != 1 || A->FaultPc == 0 ||
      F->Elr != A->FaultPc || (F->Spsr & 0x3DF) != 0x3C5 ||
      A->RecoveryPc == 0 || (A->RecoveryPc & 3) != 0) { return FALSE; }
  if (A->Operation == IrqOpBrk) { return Esr == 0xF2007355ULL; }
  if ((A->Operation >= IrqOpEl && A->Operation <= IrqOpRpr) ||
      (A->Operation >= IrqOpSetTimer && A->Operation <= IrqOpSetGroup)) {
    return Esr == 0x02000000ULL;
  }
  if (!(A->Operation == IrqOpUnmapped || A->Operation == IrqOpLoad32 ||
        A->Operation == IrqOpLoad64 || A->Operation == IrqOpLoad8 || A->Operation == IrqOpStore32)) { return FALSE; }
  if ((Esr >> 26) != 0x25 || (Esr & (1ULL << 25)) == 0 || Far != A->Address) { return FALSE; }
  Iss = Esr & 0x1FFFFFF; Dfsc = Iss & 63; Write = A->Operation == IrqOpStore32 ? 1 : 0;
  if (((Iss >> 6) & 1) != Write || (Iss & ((1ULL<<7)|(1ULL<<8)|(1ULL<<10)|(3ULL<<11))) != 0) { return FALSE; }
  if (A->Operation == IrqOpUnmapped) {
    if (A->Address != 0x40000000ULL || Dfsc < 4 || Dfsc > 7 || (Iss & (1ULL<<9)) != 0) { return FALSE; }
  } else if (!(((Dfsc >= 4 && Dfsc <= 15) || Dfsc == 0x10) &&
               ((Iss & (1ULL<<9)) == 0 || Dfsc == 0x10))) { return FALSE; }
  if ((Iss & (1ULL<<24)) != 0) {
    UINT64 Sas = A->Operation == IrqOpLoad64 ? 3 : A->Operation == IrqOpLoad8 ? 0 : 2;
    UINT64 Sf = A->Operation == IrqOpLoad64 ? 1 : 0;
    if (((Iss>>22)&3) != Sas || ((Iss>>21)&1) != 0 || ((Iss>>16)&31) != 16 ||
        ((Iss>>15)&1) != Sf || (Iss & ((1ULL<<14)|(1ULL<<13))) != 0) { return FALSE; }
  } else if ((Iss & 0x00FFE000ULL) != 0) { return FALSE; }
  return TRUE;
}

UINTN S7pIrqSync (S7P_IRQ_FRAME *F)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  UINT64 Esr, Far;
#ifndef S7P_IRQ_HOST_TEST
  __asm__ __volatile__ ("mrs %0, esr_el1\n\tmrs %1, far_el1" : "=r"(Esr), "=r"(Far));
#else
  Esr = E->FaultEsr; Far = E->FaultFar;
#endif
  E->FaultCount++; E->FaultEsr = Esr; E->FaultFar = Far;
  E->FaultElr = F->Elr; E->FaultSpsr = F->Spsr;
  E->FaultOperation = S7pIrqAccessState.Operation; E->FaultAddress = S7pIrqAccessState.Address;
  E->RecoveryPc = S7pIrqAccessState.RecoveryPc;
  if (S7pIrqInHandler != 0 || !S7pIrqAcceptFault (&S7pIrqAccessState, Esr, Far, F)) {
    E->Fatal = 1; Fail (S7pIrqBadException); return 0;
  }
  F->Elr = S7pIrqAccessState.RecoveryPc;
  S7pIrqAccessState.Active = 0;
  return 1;
}

VOID S7pIrqFatal (S7P_IRQ_FRAME *F, UINT64 Slot)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  E->Fatal = Slot + 1; E->FaultElr = F->Elr; E->FaultSpsr = F->Spsr;
  E->ReturnSafe = 0; Fail (S7pIrqBadException); Barrier ();
}

VOID S7pIrqInterrupt (S7P_IRQ_FRAME *F)
{
  S7P_IRQ_EVIDENCE *E = S7pIrqEvidence;
  S7P_IRQ_ACTION *A;
  UINT64 V = 0, Id, Delta;
  BOOLEAN Valid;
  S7pIrqInHandler = 1;
  E->IrqEntries++; E->IrqElr = F->Elr; E->IrqSpsr = F->Spsr;
  F->Spsr |= 0x80; E->ReturnSpsr = F->Spsr;
  if (E->IrqEntries != 1 || E->Armed != 1 || (E->IrqSpsr & 0x3DF) != 0x345 ||
      F->Elr < (UINTN)S7pIrqWaitStart || F->Elr >= (UINTN)S7pIrqWaitEnd) {
    E->Fatal = 1; Fail (S7pIrqBadException); goto Done;
  }
  Count (&E->IrqTick);
  A = Begin (S7pIrqActIar, 0, 0);
  if (A == NULL) { E->Fatal = 1; goto Done; }
  E->IarReads++;
  if (!S7pIrqAccess (IrqOpIar, 0, &V)) { E->Fatal = 1; goto Done; }
  Barrier (); E->IarRaw = V; A->Readback = V; A->Result = 1;
  Id = V & 0xFFFFFF;
  Valid = (V == Id) && (Id < (UINT64)E->ScanBefore.SpiWords*32 ||
    (Id >= 8192 && Id <= ((((E->Before.Value[S7pIrqSnapCtlr] >> 11) & 7) == 0) ? 65535ULL : 0xFFFFFFULL)));
  if (Id >= 1020 && Id <= 1023) { Valid = FALSE; E->SpuriousCount++; Fail (S7pIrqSpurious); }
  else if (!Valid) { E->Fatal = 1; Fail (S7pIrqUnexpected); }
  else if (Id != 27) { E->UnexpectedCount++; Fail (S7pIrqUnexpected); }
  else {
    E->OwnedCount++;
    if (!Read (IrqOpTimerCtl, 0, &E->IrqTimerCtl) || (E->IrqTimerCtl & 5) != 5 ||
        !Elapsed (E->IrqTick, E->Compare, &Delta) ||
        !Elapsed (E->IrqTick, E->StartTick, &Delta) ||
        Delta >= E->Deadline - E->StartTick) { Fail (S7pIrqEarlyIrq); }
  }
  // Deassert only our timer before dropping priority; EOI still pairs a valid
  // acknowledgement if stop readback failed. Foreground keeps IRQ masked.
  Timer (2, S7pIrqActIsrStop);
  Read (IrqOpTimerCtl, 0, &E->TimerStopCtl);
  Barrier ();
  if (Valid) {
    A = Begin (S7pIrqActEoi, Id, 0);
    if (A == NULL) { E->Fatal = 1; goto Done; }
    V = Id; E->EoiWrites++;
    if (!S7pIrqAccess (IrqOpEoi, 0, &V)) { E->Fatal = 1; goto Done; }
    Barrier (); A->Result = 1; A->Readback = Id; E->EoiCompleted = 1;
  }
Done:
  E->IrqReturned = 1; E->PendingAction = 0; Barrier (); S7pIrqInHandler = 0;
}

STATIC BOOLEAN EvidenceOk (S7P_IRQ_EVIDENCE *E)
{
  if (E == NULL || ((UINTN)E & 7) != 0) { return FALSE; }
#ifndef S7P_IRQ_HOST_TEST
  if ((UINTN)E != S7P_IRQ_EVIDENCE_ADDRESS) { return FALSE; }
#endif
  return TRUE;
}
UINTN EFIAPI S7pOneShotPrepare (S7P_IRQ_EVIDENCE *E) { (VOID)E; return S7pIrqRejected; }
UINTN EFIAPI S7pOneShotRun (S7P_IRQ_EVIDENCE *E) { (VOID)E; return S7pIrqRejected; }
UINTN EFIAPI S7pOneShotCleanup (S7P_IRQ_EVIDENCE *E) { (VOID)E; return S7pIrqRejected; }

UINTN EFIAPI S7pCpuPrepare (S7P_IRQ_EVIDENCE *E)
{
  S7P_TIMER_HANDOFF *H = HANDOFF_RECORD;
  UINTN R;
  if (!EvidenceOk (E) || mBusy || mRunAttempted || mHandoffUsed) { return S7pHandoffRejected; }
  Zero (E, sizeof (*E)); Zero (H, sizeof (*H)); S7pIrqEvidence = E;
  E->Magic = S7P_IRQ_MAGIC; E->Version = S7P_IRQ_VERSION; E->Size = sizeof (*E);
  H->Magic = S7P_HANDOFF_MAGIC; H->Version = S7P_HANDOFF_VERSION; H->Size = sizeof (*H);
  H->PollLimit = S7P_IRQ_POLL_LIMIT; H->StallLimit = S7P_IRQ_STAGNANT_LIMIT;
  mReady = FALSE; mRunAttempted = TRUE; mHandoffUsed = TRUE;
  mBusy = TRUE; mHandoffMode = TRUE; S7pIrqKeepVector = 0;
  R = S7pIrqWindow (0); mHandoffMode = FALSE; mBusy = FALSE;
  // The assembly context guard can reject before HandoffBody is entered.
  if (H->Outcome == S7pHandoffNotRun) {
    H->Outcome = S7pHandoffRejected; H->FirstFailure = E->FirstFailure;
    E->Outcome = H->Outcome; R = H->Outcome;
  }
  return R;
}

BOOLEAN EFIAPI S7pCpuPrepareValidate(VOID)
{
  UINTN R;
  if (!mPreparationHeld || mPreparationSealed || mBusy) { return FALSE; }
  mBusy=TRUE; mHandoffMode=TRUE; mPreparationOperation=1; S7pIrqKeepVector=0;
  R=S7pIrqWindow(0);
  mPreparationOperation=0; mHandoffMode=FALSE; mBusy=FALSE;
  return R==S7pHandoffSourceVerified && S7pIrqEvidence->ReturnSafe==1 &&
    S7pIrqEvidence->FirstFailure==0 && S7pIrqEvidence->FinalVbar==S7pIrqEvidence->OriginalVbar &&
    S7pIrqEvidence->FinalDaif==0x3C0;
}
UINTN EFIAPI S7pCpuPrepareRollback(VOID)
{
  UINTN R;
  if (!mPreparationHeld || mPreparationSealed || mBusy) { return S7pHandoffRejected; }
  mBusy=TRUE; mHandoffMode=TRUE; mPreparationOperation=2; S7pIrqKeepVector=0;
  R=S7pIrqWindow(0);
  mPreparationOperation=0; mHandoffMode=FALSE; mBusy=FALSE;
  return R;
}
BOOLEAN EFIAPI S7pCpuPrepareSeal(VOID)
{
  if (!mPreparationHeld || mPreparationSealed || mBusy) { return FALSE; }
  mPreparationSealed=TRUE; HANDOFF_RECORD->Reserved[1]=1; return TRUE;
}
