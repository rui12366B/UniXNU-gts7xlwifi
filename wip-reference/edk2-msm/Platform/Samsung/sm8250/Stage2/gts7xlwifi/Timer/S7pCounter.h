/** Bounded read-only architectural-counter diagnostic. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_COUNTER_H_
#define S7P_COUNTER_H_
#include <Uefi.h>

#define S7P_COUNTER_PROTOCOL_GUID {0x25a63ada,0x4da0,0x4ac8,{0xaa,0x46,0x37,0xb7,0x69,0x09,0x72,0xa8}}
#define S7P_COUNTER_REVISION 1U
#define S7P_COUNTER_RECORD_ADDRESS 0xCF020500U
#define S7P_COUNTER_RECORD_MAGIC 0x3252544350375354ULL
#define S7P_COUNTER_PROBE_READ_BUDGET 65536U
#define S7P_COUNTER_STALLED_READ_BUDGET 65536U
#define S7P_COUNTER_TICK_PERIOD 100U // 100ns units; 10 microseconds.
#define S7P_COUNTER_MIN_FREQUENCY 1000000ULL
#define S7P_COUNTER_MAX_FREQUENCY 1000000000ULL

enum { S7pCounterEntered=1, S7pCounterEnvironment, S7pCounterProbing,
  S7pCounterReady, S7pCounterWaiting, S7pCounterWaitDone, S7pCounterFailed=255 };

typedef struct {
  UINT64 Magic;
  UINT32 Version, Size;
  UINT64 Sequence, Stage, Status, CurrentEl, Mmfr0, Frequency;
  UINT64 ProbeFirst, ProbeLast, ProbeReads;
  UINT64 WaitCalls, LastWaitTicks, LastWaitTarget;
  UINT64 LastWaitStart, LastWaitEnd, LastWaitStatus, LastWaitReads;
  UINT64 Failures, Installed;
} S7P_COUNTER_RECORD;
STATIC_ASSERT (sizeof (S7P_COUNTER_RECORD) == 160, "Counter record ABI changed");

typedef struct _S7P_COUNTER_PROTOCOL S7P_COUNTER_PROTOCOL;
typedef EFI_STATUS (EFIAPI *S7P_COUNTER_READ)(S7P_COUNTER_PROTOCOL *This, UINT64 *Value);
struct _S7P_COUNTER_PROTOCOL {
  UINT64 Revision;
  UINT64 Frequency;
  CONST volatile S7P_COUNTER_RECORD *Record;
  S7P_COUNTER_READ ReadCounter;
};

typedef UINT64 (*S7P_COUNTER_SAMPLE)(VOID *Context);
typedef struct { UINT64 First, Last, Target, Reads; EFI_STATUS Status; } S7P_COUNTER_WAIT;
EFI_STATUS S7pCounterValidateEnvironment (UINT64 El, UINT64 Mmfr0, UINT64 Frequency);
EFI_STATUS S7pCounterWaitBounded (S7P_COUNTER_SAMPLE Sample, VOID *Context,
  UINT64 Frequency, UINT32 TickNumber, UINT32 TotalReadBudget,
  UINT32 StalledReadBudget, S7P_COUNTER_WAIT *Result);

UINT64 S7pReadCurrentEl (VOID); // Normalized 0,1,2,3, not encoded CurrentEL.
UINT64 S7pReadMmfr0 (VOID);
UINT64 S7pReadCounterFrequency (VOID);
UINT64 S7pReadVirtualCounter (VOID); // ISB then MRS; no timer control writes.
#endif
