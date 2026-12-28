/** Read-only SMC query backend. Production uses the pinned official ArmSmcLib.
    A power-operation FID is never placed in X0 by this module. */
#include "S7pPsciQuery.h"
#include <IndustryStandard/ArmStdSmc.h>
#include <Library/ArmSmcLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/BaseLib.h>

STATIC BOOLEAN mUsed;
STATIC BOOLEAN mHardwareCompleted;
STATIC const volatile S7P_PSCI_QUERY_RECORD *mCompletedAddress;
STATIC S7P_PSCI_QUERY_RECORD mCompletedRecord;

STATIC CONST UINT64 mFunction[S7P_PSCI_QUERY_CALLS] = {
  SMCCC_VERSION, ARM_SMC_ID_PSCI_VERSION, ARM_SMC_ID_PSCI_FEATURES,
  ARM_SMC_ID_PSCI_FEATURES, ARM_SMC_ID_PSCI_FEATURES,
  ARM_SMC_ID_PSCI_FEATURES, ARM_SMC_ID_PSCI_FEATURES,
  ARM_SMC_ID_PSCI_FEATURES, ARM_SMC_ID_PSCI_FEATURES,
  ARM_SMC_ID_PSCI_FEATURES
};
STATIC CONST UINT64 mArgument[S7P_PSCI_QUERY_CALLS] = {
  0, 0, ARM_SMC_ID_PSCI_VERSION, ARM_SMC_ID_PSCI_FEATURES,
  ARM_SMC_ID_PSCI_CPU_ON_AARCH64, ARM_SMC_ID_PSCI_AFFINITY_INFO_AARCH64,
  ARM_SMC_ID_PSCI_CPU_SUSPEND_AARCH64, ARM_SMC_ID_PSCI_CPU_OFF,
  ARM_SMC_ID_PSCI_SYSTEM_OFF, ARM_SMC_ID_PSCI_SYSTEM_RESET
};

typedef struct { UINT64 El, SpSel, Daif, Vbar, Sp0; } CONTEXT;

STATIC VOID ReadContext (CONTEXT *C) {
#ifdef S7P_PSCI_QUERY_HOST_TEST
  S7pPsciQueryHostContext (&C->El, &C->SpSel, &C->Daif, &C->Vbar, &C->Sp0);
#else
  __asm__ __volatile__ ("mrs %0, currentel\n\tmrs %1, spsel\n\tmrs %2, daif\n\tmrs %3, vbar_el1"
                       : "=r"(C->El), "=r"(C->SpSel), "=r"(C->Daif), "=r"(C->Vbar));
  C->Sp0=MAX_UINT64;
  /* SP_EL0 is not read when SP0 is the active stack. */
  if (C->El == 4 && C->SpSel == 1)
    __asm__ __volatile__ ("mrs %0, sp_el0" : "=r"(C->Sp0));
#endif
}

STATIC VOID MaskAll (VOID) {
#ifdef S7P_PSCI_QUERY_HOST_TEST
  S7pPsciQueryHostMaskAll ();
#else
  __asm__ __volatile__ ("msr daifset, #15\n\tisb" ::: "memory");
#endif
}

STATIC BOOLEAN SameContext (CONST CONTEXT *A, CONST CONTEXT *B) {
  return (BOOLEAN)(A->El==B->El && A->SpSel==B->SpSel && A->Daif==B->Daif &&
                   A->Vbar==B->Vbar && A->Sp0==B->Sp0);
}

STATIC VOID CaptureContext (volatile S7P_PSCI_QUERY_CALL *C,
                           CONST CONTEXT *B, CONST CONTEXT *A) {
  C->BeforeDaif=B->Daif; C->BeforeVbar=B->Vbar; C->BeforeSp0=B->Sp0;
  C->AfterDaif=A->Daif; C->AfterVbar=A->Vbar; C->AfterSp0=A->Sp0;
  C->BeforeCurrentEl=B->El; C->BeforeSpSel=B->SpSel;
  C->AfterCurrentEl=A->El; C->AfterSpSel=A->SpSel;
}

STATIC VOID Publish (volatile S7P_PSCI_QUERY_RECORD *R) {
  R->PublishCount++;
  MemoryFence ();
  WriteBackDataCacheRange ((VOID *)(UINTN)R, sizeof (*R));
  MemoryFence ();
}

STATIC BOOLEAN ValidVersion (UINT32 V, BOOLEAN Smccc) {
  UINT32 Major = V >> 16;
  UINT32 Minor = V & 0xffffU;
  /* This candidate deliberately understands PSCI1.0/1.1 and SMCCC1.1..1.3.
     New revisions require an explicit reviewed policy change. */
  return (BOOLEAN)(Major == 1 && (Smccc ? (Minor >= 1 && Minor <= 3) : Minor <= 1));
}

STATIC UINT64 Validation (UINTN Index, UINT32 Value) {
  if (Index == 0) {
    if (Value == 0xffffffffU) return S7P_PSCI_VALID_SMCCC_LEGACY;
    return ValidVersion (Value, TRUE) ? S7P_PSCI_VALID_VERSION : 0;
  }
  if (Index == 1) return ValidVersion (Value, FALSE) ? S7P_PSCI_VALID_VERSION : 0;
  if (Index == 6) return (Value & ~3U) == 0 ? S7P_PSCI_VALID_SUSPEND_FEATURES : 0;
  /* DEN0022D table11 reserves all feature bits for the other queried FIDs. */
  return Value == 0 ? S7P_PSCI_VALID_FEATURE_ZERO : 0;
}

STATIC BOOLEAN Aligned (CONST VOID *P) {
  return (BOOLEAN)(P != NULL && (((UINTN)P & 7U) == 0));
}

BOOLEAN EFIAPI S7pPsciQueryTranscriptValid (
  const volatile S7P_PSCI_QUERY_RECORD *R
  ) {
  UINTN I;
  if (!Aligned ((CONST VOID *)(UINTN)R)) return FALSE;
  if (R->Magic != S7P_PSCI_QUERY_MAGIC || R->Revision != S7P_PSCI_QUERY_REVISION ||
      R->Bytes != sizeof (*R) ||
      (R->Source != S7P_PSCI_SOURCE_SMC && R->Source != S7P_PSCI_SOURCE_HOST_MOCK) ||
      R->State != S7P_PSCI_COMPLETE || R->Failure != 0 ||
      R->PlannedCalls != S7P_PSCI_QUERY_CALLS || R->StartedCalls != S7P_PSCI_QUERY_CALLS ||
      R->ReturnedCalls != S7P_PSCI_QUERY_CALLS || R->ValidatedCalls != S7P_PSCI_QUERY_CALLS ||
      R->PendingIndex != S7P_PSCI_NO_PENDING || R->Conduit != 1 ||
      R->InitialCurrentEl != 4 || R->InitialSpSel != 1 || R->InitialDaif != 0x3c0 ||
      R->InitialVbar == 0 || (R->InitialVbar & 2047U) != 0 ||
      R->InitialSp0 == 0 || (R->InitialSp0 & 15U) != 0 ||
      R->PublishCount != 32 || R->Guard != 0) return FALSE;
  for (I=0; I<3; I++) if (R->ReservedHeader[I] != 0) return FALSE;
  for (I=0; I<32; I++) if (R->ReservedTail[I] != 0) return FALSE;
  for (I=0; I<S7P_PSCI_QUERY_CALLS; I++) {
    const volatile S7P_PSCI_QUERY_CALL *C = &R->Call[I];
    if (C->FunctionId != mFunction[I] || C->Argument1 != mArgument[I] ||
        C->State != S7P_PSCI_CALL_VALIDATED || C->Reserved != 0 ||
        C->Return32 != (UINT32)C->RawX0 || C->Validation == 0 ||
        C->Validation != Validation (I, (UINT32)C->RawX0) ||
        C->BeforeDaif != R->InitialDaif || C->AfterDaif != C->BeforeDaif ||
        C->BeforeVbar != R->InitialVbar || C->AfterVbar != C->BeforeVbar ||
        C->BeforeSp0 != R->InitialSp0 || C->AfterSp0 != C->BeforeSp0 ||
        C->BeforeCurrentEl != 4 || C->AfterCurrentEl != 4 ||
        C->BeforeSpSel != 1 || C->AfterSpSel != 1) return FALSE;
  }
  return (BOOLEAN)(R->SmcccVersion32 == R->Call[0].Return32 &&
                   R->PsciVersion32 == R->Call[1].Return32);
}

EFI_STATUS EFIAPI S7pPsciGetDiagnosticArmBootArch (
  const volatile S7P_PSCI_QUERY_RECORD *R, UINT16 *Flags
  ) {
  UINTN I;
  CONST volatile UINT8 *Now;
  CONST UINT8 *Saved;
  if (Flags == NULL || !Aligned ((CONST VOID *)(UINTN)R)) return EFI_INVALID_PARAMETER;
  if (!mHardwareCompleted || R != mCompletedAddress ||
      R->Source != S7P_PSCI_SOURCE_SMC || !S7pPsciQueryTranscriptValid (R)) return EFI_NOT_READY;
  Now = (CONST volatile UINT8 *)R;
  Saved = (CONST UINT8 *)&mCompletedRecord;
  for (I=0; I<sizeof (*R); I++) if (Now[I] != Saved[I]) return EFI_COMPROMISED_DATA;
  *Flags = 1; /* PSCI implemented; queried through SMC, never HVC. */
  return EFI_SUCCESS;
}

EFI_STATUS EFIAPI S7pPsciQueryRun (
  volatile S7P_PSCI_QUERY_RECORD *R, UINTN Bytes
  ) {
  UINTN I;
  CONTEXT Initial;
  CONST volatile UINT8 *BytesIn;
  if (!Aligned ((CONST VOID *)(UINTN)R) || Bytes != sizeof (*R)) return EFI_INVALID_PARAMETER;
  if (mUsed) return EFI_ALREADY_STARTED;
  BytesIn = (CONST volatile UINT8 *)R;
  for (I=0; I<sizeof (*R); I++) if (BytesIn[I] != 0) return EFI_INVALID_PARAMETER;
  mUsed = TRUE;
#ifdef S7P_PSCI_QUERY_HOST_TEST
  R->Source = S7P_PSCI_SOURCE_HOST_MOCK;
#else
  R->Source = S7P_PSCI_SOURCE_SMC;
#endif
  ReadContext (&Initial);
  R->Magic=S7P_PSCI_QUERY_MAGIC; R->Revision=S7P_PSCI_QUERY_REVISION;
  R->Bytes=sizeof (*R); R->State=S7P_PSCI_RUNNING;
  R->PlannedCalls=S7P_PSCI_QUERY_CALLS; R->PendingIndex=S7P_PSCI_NO_PENDING;
  R->Conduit=1; R->InitialCurrentEl=Initial.El; R->InitialSpSel=Initial.SpSel;
  R->InitialDaif=Initial.Daif; R->InitialVbar=Initial.Vbar; R->InitialSp0=Initial.Sp0;
  if (Initial.El != 4 || Initial.SpSel != 1 || Initial.Daif != 0x3c0 ||
      Initial.Vbar == 0 || (Initial.Vbar & 2047U) != 0 ||
      Initial.Sp0 == 0 || (Initial.Sp0 & 15U) != 0) {
    MaskAll ();
    R->Failure=S7P_PSCI_FAILURE_CONTEXT; R->State=S7P_PSCI_FAILED; Publish (R);
    return EFI_UNSUPPORTED;
  }
  Publish (R);
  for (I=0; I<S7P_PSCI_QUERY_CALLS; I++) {
    ARM_SMC_ARGS Args = {0};
    CONTEXT Before, After;
    volatile S7P_PSCI_QUERY_CALL *C=&R->Call[I];
    /* All eight input words are defined; no private pointer enters the SMC. */
    Args.Arg0=(UINTN)mFunction[I]; Args.Arg1=(UINTN)mArgument[I];
    ReadContext (&Before);
    if (!SameContext (&Before, &Initial)) {
      MaskAll (); R->Failure=S7P_PSCI_FAILURE_CONTEXT_CHANGED; R->Guard=I+1;
      R->State=S7P_PSCI_FAILED; CaptureContext (C, &Before, &Before); Publish (R);
      return EFI_ABORTED;
    }
    C->FunctionId=mFunction[I]; C->Argument1=mArgument[I];
    C->BeforeDaif=Before.Daif; C->BeforeVbar=Before.Vbar; C->BeforeSp0=Before.Sp0;
    C->BeforeCurrentEl=Before.El; C->BeforeSpSel=Before.SpSel;
    C->State=S7P_PSCI_CALL_PENDING; R->PendingIndex=I; R->StartedCalls++;
    Publish (R);
    ArmCallSmc (&Args);
    /* No catch/timeout/retry fabricates a return from the instruction above. */
    ReadContext (&After);
    if (!SameContext (&Before, &After)) MaskAll ();
    CaptureContext (C, &Before, &After);
    C->RawX0=Args.Arg0; C->RawX1=Args.Arg1; C->RawX2=Args.Arg2; C->RawX3=Args.Arg3;
    C->Return32=(UINT32)Args.Arg0;
    C->State=S7P_PSCI_CALL_RETURNED; R->ReturnedCalls++; R->PendingIndex=S7P_PSCI_NO_PENDING;
    Publish (R);
    if (!SameContext (&Before, &After)) {
      R->Failure=S7P_PSCI_FAILURE_CONTEXT_CHANGED; R->Guard=I+1;
      C->State=S7P_PSCI_CALL_REJECTED; R->State=S7P_PSCI_FAILED;
      Publish (R); return EFI_ABORTED;
    }
    C->Validation=Validation (I, (UINT32)Args.Arg0);
    if (I == 0) R->SmcccVersion32=C->Return32;
    if (I == 1) R->PsciVersion32=C->Return32;
    if (C->Validation == 0) {
      C->State=S7P_PSCI_CALL_REJECTED; R->State=S7P_PSCI_FAILED;
      R->Failure=I == 0 ? S7P_PSCI_FAILURE_SMCCC :
                 I == 1 ? S7P_PSCI_FAILURE_VERSION : S7P_PSCI_FAILURE_FEATURE;
      Publish (R); return EFI_UNSUPPORTED;
    }
    C->State=S7P_PSCI_CALL_VALIDATED; R->ValidatedCalls++; Publish (R);
  }
  R->State=S7P_PSCI_COMPLETE; Publish (R);
  if (!S7pPsciQueryTranscriptValid (R)) {
    R->State=S7P_PSCI_FAILED; R->Failure=S7P_PSCI_FAILURE_INTEGRITY; Publish (R);
    return EFI_COMPROMISED_DATA;
  }
  for (I=0; I<sizeof (*R); I++)
    ((UINT8 *)&mCompletedRecord)[I]=((CONST volatile UINT8 *)R)[I];
  mCompletedAddress=R;
#ifndef S7P_PSCI_QUERY_HOST_TEST
  mHardwareCompleted=TRUE;
#endif
  return EFI_SUCCESS;
}

#ifdef S7P_PSCI_QUERY_HOST_TEST
VOID S7pPsciQueryHostReset (VOID) {
  mUsed=FALSE; mHardwareCompleted=FALSE; mCompletedAddress=NULL;
}
#endif
