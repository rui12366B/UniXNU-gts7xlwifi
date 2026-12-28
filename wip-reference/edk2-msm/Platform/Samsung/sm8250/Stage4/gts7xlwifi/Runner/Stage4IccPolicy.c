/** Fixed read sequence and result validation; no hardware or firmware calls.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage4IccPolicy.h"
#include <Library/BaseMemoryLib.h>

STATIC volatile UINT64 *IccSlot (volatile S7P_STAGE4_RECORD *R, UINTN Index)
{
  switch (Index) {
    case 0: return &R->IccSre;
    case 1: return &R->IccCtlr;
    case 2: return &R->IccPmr;
    case 3: return &R->IccBpr1;
    case 4: return &R->IccIgrpen1;
    default: return NULL;
  }
}

EFI_STATUS Stage4IccBegin (volatile S7P_STAGE4_RECORD *R, UINTN Index)
{
  UINT64 Prefix, Op;
  UINTN I;
  if (R == NULL || Index >= 5) { return EFI_INVALID_PARAMETER; }
  if (R->CurrentEl != 1 || R->Daif != 0x3C0 || ((R->Pfr0 >> 24) & 15) == 0 ||
      R->BrkRecovered != 1 || R->AbortRecovered != 1) { return EFI_UNSUPPORTED; }
  Prefix = ((UINT64)1 << Index) - 1;
  if (R->IccValidMask != Prefix || R->IccAttemptedMask != Prefix ||
      R->IccPendingOperation != 0 ||
      (Index == 0 ? R->IccStatus != EFI_NOT_READY :
       (R->IccStatus != EFI_SUCCESS || (R->IccSre & 1) == 0))) { return EFI_ACCESS_DENIED; }
  Op = S7pGuardIccSre + Index;
  *IccSlot (R, Index) = 0;
  for (I = 0; I < ARRAY_SIZE (R->LastGuardResult); I++) { R->LastGuardResult[I] = 0; }
  R->IccAttemptedMask |= (UINT64)1 << Index;
  R->IccPendingOperation = Op;
  R->IccStatus = EFI_NOT_READY;
  R->LastOperation = Op; R->LastSelector = 0; R->ProbeCount++;
  return EFI_SUCCESS;
}

EFI_STATUS Stage4IccAccept (volatile S7P_STAGE4_RECORD *R, UINTN Index,
  UINTN Outcome, CONST S7P_GUARD_RESULT *G)
{
  EFI_STATUS Status = EFI_COMPROMISED_DATA;
  UINT64 Op, Prefix;
  if (R == NULL || G == NULL || Index >= 5) { return EFI_INVALID_PARAMETER; }
  Op = S7pGuardIccSre + Index;
  Prefix = ((UINT64)1 << Index) - 1;
  if (R->IccPendingOperation != Op || R->IccValidMask != Prefix ||
      R->IccAttemptedMask != (Prefix | ((UINT64)1 << Index)) ||
      R->IccStatus != EFI_NOT_READY) { goto Done; }
  if (G->Version != S7P_GUARD_VERSION || G->Size != sizeof (*G) ||
      G->Operation != Op || G->Selector != 0 || G->Outcome != Outcome ||
      G->CurrentEl != 1 || G->CurrentEl != R->CurrentEl || G->Kind != 4 || G->Address != 0 ||
      G->OriginalVbar == 0 || (G->OriginalVbar & 0x7FF) != 0 ||
      G->OriginalVbar != R->Vbar || G->OriginalVbar != G->RestoredVbar ||
      G->OriginalDaif != 0x3C0 || G->OriginalDaif != R->Daif ||
      G->OriginalDaif != G->RestoredDaif || G->Reserved != 0 ||
      G->FaultPc == 0 || (G->FaultPc & 3) != 0 || G->RecoveryPc == 0 ||
      (G->RecoveryPc & 3) != 0 || G->FaultPc == G->RecoveryPc) { goto Done; }
  if (Outcome == S7P_GUARD_UNSUPPORTED && G->Esr == 0x02000000ULL) {
    // This is a local, precise UNDEFINED recovered by the fixed-op guard.
    // It is not evidence that an EL2/EL3 trap was caught, and provides no value.
    if (G->Elr != G->FaultPc || (G->Spsr & 0x1F) != 5 ||
        (G->Spsr & 0x3C0) != 0x3C0) { goto Done; }
    R->RecoverCount++;
    CopyMem ((VOID *)(UINTN)&R->LastRecoveredResult[0], G, sizeof (*G));
    Status = EFI_UNSUPPORTED;
    goto Done;
  }
  if (G->Esr != 0 || G->Elr != 0 || G->Far != 0 || G->Spsr != 0 ||
      G->Value > MAX_UINT32) { goto Done; }
  if (Outcome == S7P_GUARD_COMPLETED) {
    if (Index == 0 && (G->Value & 1) == 0) { goto Done; }
    Status = EFI_SUCCESS;
  } else if (Outcome == S7P_GUARD_UNSUPPORTED && Index == 0 && (G->Value & 1) == 0) {
    // The SRE read itself completed; preserve the zero/disabled value but stop.
    Status = EFI_UNSUPPORTED;
  } else { goto Done; }
  *IccSlot (R, Index) = G->Value;
  R->IccValidMask |= (UINT64)1 << Index;
  R->ReadCount++;
Done:
  R->IccPendingOperation = 0;
  R->IccStatus = Status;
  return Status;
}
