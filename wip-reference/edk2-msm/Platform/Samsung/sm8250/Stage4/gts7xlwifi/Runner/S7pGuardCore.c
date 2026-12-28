/** @file Fixed operation/address policy and exact synchronous-fault classifier.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pGuardInternal.h"
#ifndef S7P_GUARD_ENABLE_GIC_READS
#define S7P_GUARD_ENABLE_GIC_READS 0
#endif
#if S7P_GUARD_ENABLE_GIC_READS
#error Stage4 ICC candidate must not enable GIC MMIO reads
#endif
#ifndef S7P_GUARD_ENABLE_UNMAPPED_TEST
#define S7P_GUARD_ENABLE_UNMAPPED_TEST 0
#endif

#ifndef S7P_GUARD_ENABLE_ICC_READS
#define S7P_GUARD_ENABLE_ICC_READS 0
#endif

STATIC BOOLEAN mBrkPassed, mAbortPassed;
STATIC BOOLEAN mIccReady, mIccStopped;
STATIC UINT64 mOffsets[S7P_GUARD_MAX_FRAMES];
STATIC UINT64 mTypers[S7P_GUARD_MAX_FRAMES];
STATIC UINTN mKnown = 1;
STATIC UINT32 mValidated;

BOOLEAN EFIAPI S7pGuardGetFrameOffset (UINTN Index, UINT64 *Offset)
{
  if (Offset == NULL || Index >= mKnown) { return FALSE; }
  *Offset = mOffsets[Index];
  return TRUE;
}

BOOLEAN EFIAPI S7pGuardAcceptFault (CONST S7P_GUARD_DESCRIPTOR *D, CONST S7P_GUARD_RESULT *R)
{
  UINT64 Iss, Dfsc, Mode;
  if (D == NULL || R == NULL || R->Version != S7P_GUARD_VERSION || R->Size != sizeof (*R) ||
      (R->CurrentEl != 1 && R->CurrentEl != 2) ||
      R->FaultPc == 0 || (R->FaultPc & 3) != 0 || R->RecoveryPc == 0 ||
      (R->RecoveryPc & 3) != 0 || R->FaultPc == R->RecoveryPc ||
      R->Elr != R->FaultPc || R->Operation != D->Operation ||
      R->Selector != D->Selector || R->Kind != D->Kind || R->Address != D->Address) { return FALSE; }
  Mode = R->CurrentEl == 1 ? 5 : 9; // Same EL, AArch64, SP_ELx.
  if ((R->Spsr & 0x1f) != Mode || (R->Spsr & 0x3c0) != 0x3c0) { return FALSE; }
  if (D->Kind == S7P_GUARD_KIND_BRK) {
    return D->Operation == S7pGuardBrk && R->Esr == (0xf2000000ULL | S7P_GUARD_BRK_IMMEDIATE);
  }
  if (D->Kind == S7P_GUARD_KIND_MRS) {
    // Same-EL UNDEFINED only. EC=0x18 is a higher-EL trap, not ours to repair.
    BOOLEAN CpuRead = D->Operation >= S7pGuardCurrentEl && D->Operation <= S7pGuardTtbr0 &&
                      D->Operation != S7pGuardOriginalDaif && D->Operation != S7pGuardOriginalVbar;
    BOOLEAN IccRead = D->Operation >= S7pGuardIccSre && D->Operation <= S7pGuardIccIgrpen1 &&
                      R->CurrentEl == 1 && D->Selector == 0 && D->Address == 0 &&
                      D->RegisterId == D->Operation;
    return (CpuRead || IccRead) && R->Esr == 0x02000000ULL;
  }
  if (D->Kind != S7P_GUARD_KIND_LOAD32 && D->Kind != S7P_GUARD_KIND_LOAD64) { return FALSE; }
  if (D->Operation != S7pGuardUnmapped32 &&
      !((D->Operation >= S7pGuardGicdPidr2 && D->Operation <= S7pGuardGicdCtlr) ||
        (D->Operation >= S7pGuardGicrTyper && D->Operation <= S7pGuardGicrIcfgr1))) { return FALSE; }
  if ((D->Kind == S7P_GUARD_KIND_LOAD64) != (D->Operation == S7pGuardGicrTyper) ||
      (D->Address & (D->Kind == S7P_GUARD_KIND_LOAD64 ? 7 : 3)) != 0) { return FALSE; }
  if ((R->Esr >> 26) != 0x25 || (R->Esr & (1ULL << 25)) == 0 || R->Far != D->Address) { return FALSE; }
  Iss = R->Esr & 0x1ffffff;
  // No write, table walk, cache maintenance, invalid FAR or SET/RAS recovery.
  if ((Iss & ((1ULL << 6) | (1ULL << 7) | (1ULL << 8) | (1ULL << 10) | (3ULL << 11))) != 0) { return FALSE; }
  Dfsc = Iss & 0x3f;
  if (D->Operation == S7pGuardUnmapped32) {
    if (D->Kind != S7P_GUARD_KIND_LOAD32 || D->Address != S7P_GUARD_UNMAPPED_ADDRESS ||
        Dfsc < 4 || Dfsc > 7 || (Iss & (1ULL << 9)) != 0) { return FALSE; }
  } else {
    // Only translation/access/permission or a precise synchronous external abort.
    if (!((Dfsc >= 4 && Dfsc <= 15) || Dfsc == 0x10)) { return FALSE; }
    if ((Iss & (1ULL << 9)) != 0 && Dfsc != 0x10) { return FALSE; }
  }
  if ((Iss & (1ULL << 24)) != 0) {
    // LDR W0/X0, unsigned, not acquire/release. Reject incorrect instruction syndrome.
    UINT64 Sas = D->Kind == S7P_GUARD_KIND_LOAD32 ? 2 : 3;
    UINT64 Sf = D->Kind == S7P_GUARD_KIND_LOAD32 ? 0 : 1;
    if (((Iss >> 22) & 3) != Sas || ((Iss >> 21) & 1) != 0 ||
        ((Iss >> 16) & 31) != 0 || ((Iss >> 15) & 1) != Sf ||
        ((Iss >> 14) & 1) != 0 || (Iss & (1ULL << 13)) != 0) { return FALSE; }
  } else if ((Iss & 0x00ffe000ULL) != 0) { return FALSE; }
  return TRUE;
}

UINTN EFIAPI S7pGuardProbe (UINT64 Operation, UINT64 Selector, S7P_GUARD_RESULT *R)
{
  S7P_GUARD_DESCRIPTOR D;
  UINTN I, Status;
  UINT64 Offset = 0;
  BOOLEAN IccRead = Operation >= S7pGuardIccSre && Operation <= S7pGuardIccIgrpen1;
  if (R == NULL || ((UINTN)R & 7) != 0) { return S7P_GUARD_REJECTED; }
  for (I = 0; I < sizeof (*R) / sizeof (UINT64); I++) { ((UINT64 *)R)[I] = 0; }
  R->Version = S7P_GUARD_VERSION; R->Size = sizeof (*R);
  R->Operation = Operation; R->Selector = Selector; R->Outcome = S7P_GUARD_REJECTED;
  D.Kind = 0; D.RegisterId = Operation; D.Address = 0; D.Operation = Operation; D.Selector = Selector;
  if (Operation == S7pGuardBrk && Selector == 0) { D.Kind = S7P_GUARD_KIND_BRK; }
  else if (Operation == S7pGuardUnmapped32 && Selector == 0) {
    if (!S7P_GUARD_ENABLE_UNMAPPED_TEST || !mBrkPassed) { return R->Outcome; }
    D.Kind = S7P_GUARD_KIND_LOAD32; D.Address = S7P_GUARD_UNMAPPED_ADDRESS;
  } else if (IccRead) {
    if (!S7P_GUARD_ENABLE_ICC_READS || Selector != 0 || !mBrkPassed || !mAbortPassed ||
        mIccStopped || (Operation != S7pGuardIccSre && !mIccReady)) { return R->Outcome; }
    D.Kind = S7P_GUARD_KIND_MRS;
    if (Operation == S7pGuardIccSre) { mIccReady = FALSE; }
  } else if (Operation >= S7pGuardCurrentEl && Operation <= S7pGuardTtbr0 && Selector == 0) {
    if (!mBrkPassed) { return R->Outcome; }
    D.Kind = S7P_GUARD_KIND_MRS;
  } else {
    if (!S7P_GUARD_ENABLE_GIC_READS || !mBrkPassed || !mAbortPassed) { return R->Outcome; }
    D.Kind = S7P_GUARD_KIND_LOAD32;
    if (Operation >= S7pGuardGicdPidr2 && Operation <= S7pGuardGicdCtlr && Selector == 0) {
      CONST UINT64 Offsets[] = { 0xffe8, 8, 4, 0 };
      D.Address = 0x17a00000ULL + Offsets[Operation - S7pGuardGicdPidr2];
    } else if (Operation >= S7pGuardGicrTyper && Operation <= S7pGuardGicrIcfgr1 && Selector < mKnown) {
      CONST UINT64 Offsets[] = { 8, 4, 0x14, 0x10080, 0x10100, 0x10d00, 0x10c04 };
      if (Operation != S7pGuardGicrTyper && (mValidated & (1U << Selector)) == 0) { return R->Outcome; }
      Offset = mOffsets[Selector];
      if (Offset > 0xe0000 || (Offset & 0x1ffff) != 0) { return R->Outcome; }
      D.Address = 0x17a60000ULL + Offset + Offsets[Operation - S7pGuardGicrTyper];
      if (Operation == S7pGuardGicrTyper) { D.Kind = S7P_GUARD_KIND_LOAD64; }
    } else { return R->Outcome; }
  }
  R->Address = D.Address; R->Kind = D.Kind;
  Status = S7pGuardExecute (&D, R);
  if (IccRead) { mIccStopped = TRUE; } // Only a fully validated success reopens this chain.
  if (Status != R->Outcome || Status > S7P_GUARD_REJECTED) { R->Outcome = S7P_GUARD_REJECTED; return R->Outcome; }
  if (Status == S7P_GUARD_RECOVERED && !S7pGuardAcceptFault (&D, R)) {
    R->Outcome = S7P_GUARD_REJECTED; return R->Outcome;
  }
  if (IccRead) {
    if (Status == S7P_GUARD_REJECTED) { return Status; }
    if (R->CurrentEl != 1 || R->OriginalVbar == 0 ||
        R->OriginalVbar != R->RestoredVbar || R->OriginalDaif != R->RestoredDaif ||
        R->FaultPc == 0 || R->RecoveryPc == 0 || (R->FaultPc & 3) != 0 ||
        (R->RecoveryPc & 3) != 0 || R->FaultPc == R->RecoveryPc) {
      R->Outcome = S7P_GUARD_REJECTED; return R->Outcome;
    }
    if (Status == S7P_GUARD_RECOVERED) {
      R->Value = 0; R->Outcome = S7P_GUARD_UNSUPPORTED; return R->Outcome;
    }
    if (R->Esr != 0 || R->Elr != 0 || R->Spsr != 0) {
      R->Outcome = S7P_GUARD_REJECTED; return R->Outcome;
    }
    if (Operation == S7pGuardIccSre) {
      if ((R->Value & 1) == 0) { R->Outcome = S7P_GUARD_UNSUPPORTED; return R->Outcome; }
      mIccReady = TRUE;
    }
    mIccStopped = FALSE;
  }
  if (Status == S7P_GUARD_RECOVERED && Operation == S7pGuardBrk && S7pGuardAcceptFault (&D, R)) { mBrkPassed = TRUE; }
  if (Status == S7P_GUARD_RECOVERED && Operation == S7pGuardUnmapped32 && S7pGuardAcceptFault (&D, R)) { mAbortPassed = TRUE; }
  if (Status == S7P_GUARD_COMPLETED && Operation == S7pGuardGicrTyper) {
    if ((mValidated & (1U << Selector)) != 0 && mTypers[Selector] != R->Value) {
      R->Outcome = S7P_GUARD_REJECTED; return R->Outcome;
    }
    mTypers[Selector] = R->Value;
    mValidated |= 1U << Selector;
    // Only extend the last known prefix. No caller-provided address or offset.
    if (Selector + 1 == mKnown && mKnown < S7P_GUARD_MAX_FRAMES && (R->Value & (1ULL << 4)) == 0) {
      UINT64 Next = Offset + ((R->Value & 2) != 0 ? 0x40000 : 0x20000);
      if (Next <= 0xe0000) { mOffsets[mKnown++] = Next; }
    }
  }
  return Status;
}
