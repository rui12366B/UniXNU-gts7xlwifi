/** Isolated diagnostic PSCI query contract. No fixed address or 6f ABI. */
#ifndef S7P_PSCI_QUERY_H
#define S7P_PSCI_QUERY_H
#include <Uefi.h>

#define S7P_PSCI_QUERY_MAGIC  0x3159525150375354ULL
#define S7P_PSCI_QUERY_REVISION  1
#define S7P_PSCI_QUERY_CALLS  10
#define S7P_PSCI_QUERY_BYTES  2048
#define S7P_PSCI_NO_PENDING  MAX_UINT64
#define S7P_PSCI_SOURCE_SMC  1
#define S7P_PSCI_SOURCE_HOST_MOCK  2
#define S7P_PSCI_RUNNING  1
#define S7P_PSCI_COMPLETE  2
#define S7P_PSCI_FAILED  3
#define S7P_PSCI_CALL_PENDING  1
#define S7P_PSCI_CALL_RETURNED  2
#define S7P_PSCI_CALL_VALIDATED  3
#define S7P_PSCI_CALL_REJECTED  4
#define S7P_PSCI_FAILURE_CONTEXT  1
#define S7P_PSCI_FAILURE_SMCCC  2
#define S7P_PSCI_FAILURE_VERSION  3
#define S7P_PSCI_FAILURE_FEATURE  4
#define S7P_PSCI_FAILURE_CONTEXT_CHANGED  5
#define S7P_PSCI_FAILURE_INTEGRITY  6
#define S7P_PSCI_VALID_VERSION  1
#define S7P_PSCI_VALID_SMCCC_LEGACY  2
#define S7P_PSCI_VALID_FEATURE_ZERO  3
#define S7P_PSCI_VALID_SUSPEND_FEATURES  4

typedef struct {
  UINT64 FunctionId, Argument1, State;
  UINT64 RawX0, RawX1, RawX2, RawX3;
  UINT64 Return32, Validation, Reserved;
  UINT64 BeforeDaif, BeforeVbar, BeforeSp0;
  UINT64 AfterDaif, AfterVbar, AfterSp0;
  UINT64 BeforeCurrentEl, BeforeSpSel, AfterCurrentEl, AfterSpSel;
} S7P_PSCI_QUERY_CALL;

typedef struct {
  UINT64 Magic, Revision, Bytes, Source, State, Failure;
  UINT64 PlannedCalls, StartedCalls, ReturnedCalls, ValidatedCalls, PendingIndex;
  UINT64 SmcccVersion32, PsciVersion32, Conduit;
  UINT64 InitialCurrentEl, InitialSpSel, InitialDaif, PublishCount, Guard;
  UINT64 InitialVbar, InitialSp0;
  UINT64 ReservedHeader[3];
  S7P_PSCI_QUERY_CALL Call[S7P_PSCI_QUERY_CALLS];
  UINT64 ReservedTail[32];
} S7P_PSCI_QUERY_RECORD;

STATIC_ASSERT (sizeof (S7P_PSCI_QUERY_CALL) == 160, "PSCI call ABI");
STATIC_ASSERT (sizeof (S7P_PSCI_QUERY_RECORD) == S7P_PSCI_QUERY_BYTES, "PSCI record ABI");

/** Single BSP, single use per module lifetime. Caller owns persistent writable
    8-byte-aligned, zero-filled Record of exactly sizeof(*Record) bytes. Caller
    has already established EL1h and DAIF=0x3c0. No BS calls or exception-vector
    changes occur. A trapping/nonreturning SMC never becomes Complete. */
EFI_STATUS EFIAPI S7pPsciQueryRun (
  volatile S7P_PSCI_QUERY_RECORD *Record, UINTN RecordBytes
  );

/** Pure transcript consistency only. It accepts explicit HOST_MOCK records;
    it grants no permission to publish tables and proves no physical support. */
BOOLEAN EFIAPI S7pPsciQueryTranscriptValid (
  const volatile S7P_PSCI_QUERY_RECORD *Record
  );

/** Returns ARM_BOOT_ARCH=1 only for this module's unchanged completed record
    produced by its real ArmCallSmc path. No flag is written on rejection.
    This is a diagnostic interface-advertisement gate, not full PSCI compliance,
    successful CPU_ON, SMP, suspend/reset, or Windows kernel qualification. */
EFI_STATUS EFIAPI S7pPsciGetDiagnosticArmBootArch (
  const volatile S7P_PSCI_QUERY_RECORD *Record, UINT16 *ArmBootArch
  );

#ifdef S7P_PSCI_QUERY_HOST_TEST
/** Host tests only; absent from the production object. */
VOID S7pPsciQueryHostReset (VOID);
VOID S7pPsciQueryHostContext (UINT64 *El, UINT64 *SpSel, UINT64 *Daif,
                            UINT64 *Vbar, UINT64 *Sp0);
VOID S7pPsciQueryHostMaskAll (VOID);
#endif
#endif
