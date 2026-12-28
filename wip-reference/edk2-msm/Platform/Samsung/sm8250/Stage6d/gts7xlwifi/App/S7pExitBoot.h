/** @file Stage6d private loader-to-diagnostic handoff, ABI v1.
  This is not an OS-facing or runtime UEFI protocol. Its one callback is cached
  before the first EBS attempt and entered only as a private, owned-image tail.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_EXIT_BOOT_H
#define S7P_EXIT_BOOT_H
#include <Uefi.h>
#include <Protocol/Runtime.h>
#include <Protocol/Timer.h>
#include <Protocol/Cpu.h>

#define S7P_EBS_HANDOFF_GUID {0x5203d70f,0x2b72,0x4fbf,{0x96,0xce,0x0e,0xbf,0x0f,0xe7,0x9e,0x2a}}
#define S7P_EBS_CHILD_FILE_GUID {0xe370e244,0x6f52,0x471f,{0x86,0x2c,0x3a,0x23,0xff,0x43,0xab,0x40}}
#define S7P_EBS_MAGIC 0x3142534550375354ULL
#define S7P_EBS_HANDOFF_MAGIC 0x31464F4850375354ULL
#define S7P_EBS_VERSION 1ULL
#define S7P_EBS_RECORD_ADDRESS 0xCF02F000ULL
#define S7P_EBS_RECORD_SIZE 4096ULL
#define S7P_EBS_POOL_BASE 0xC0000000ULL
#define S7P_EBS_POOL_END 0xCDFC0000ULL
#define S7P_EBS_CPU_BASE 0xCF025000ULL
#define S7P_EBS_TIMER_BASE 0xCF02E000ULL
#define S7P_EBS_MAP_MAX (1024ULL*1024ULL)
#define S7P_EBS_SAMPLE_COUNT 16U
#define S7P_EBS_MAX_DESCRIPTOR_SIZE 256ULL
#define S7P_EBS_ITERATIONS 50000000ULL
#define S7P_EBS_HARD_TICKS 64ULL
#define S7P_EBS_PERIOD_100NS 100000ULL
#define S7P_EBS_EVIDENCE_FLAGS_ALL 0x7FFFFFFULL

// 0x100=entry, 0x110=validated private handoff, 0x120=resources ready,
// 0x130=real Core events, 0x140=map captured, 0x150=stale key rejected,
// 0x160=fresh EBS succeeded, 0x170=post-exit invariants, 0x180=terminal.
// Failure is 0x1FF; FailedAt preserves the last phase. State 0x180 only becomes
// green when the parent's no-BS finalizer independently verifies quiet hardware.
enum { S7pEbsEntry=0x100, S7pEbsValidated=0x110, S7pEbsResources=0x120,
 S7pEbsEvents=0x130, S7pEbsMap=0x140, S7pEbsStale=0x150,
 S7pEbsExited=0x160, S7pEbsPost=0x170, S7pEbsTerminal=0x180, S7pEbsFailed=0x1FF };

typedef struct {
 UINT64 Type,PhysicalStart,VirtualStart,NumberOfPages,Attribute;
 UINT64 OriginalIndex,Reserved0,Reserved1;
} S7P_EBS_MAP_SAMPLE;
STATIC_ASSERT(sizeof(S7P_EBS_MAP_SAMPLE)==64,"EBS map sample ABI");

typedef struct {
 UINT64 Magic,Version,Size,State,FirstFailure,FailedAt,Flags,FinalStatus;
 UINT64 ParentHandle,ChildHandle,SystemTable,BootServices,RuntimeServices,RuntimeArch;
 UINT64 ChildImageBase,ChildImageSize,ParentImageBase,ParentImageSize;
 UINT64 ChildCodeType,ChildDataType,ProtocolMatched,HandoffCrc,InitialTpl,InitialDaif;
 UINT64 RuntimePresent,RuntimeAtEntry,RuntimeAfterStale,RuntimeAfterExit;
 UINT64 CrcServiceStatus,CrcServiceValue,SystemCrcBefore,BootCrcBefore,RuntimeCrcBefore;
 UINT64 MapAddress,MapCapacity,MapSize,MapKey,DescriptorSize,DescriptorVersion,DescriptorCount;
 UINT64 MapCrc,ConventionalBytes,RuntimeBytes,LoaderBytes,BootServicesBytes,ReservedBytes;
 UINT64 PoolViolation,OverlapViolation,MapInvalidField,SampleCount;
 UINT64 InitialMapProbeStatus,InitialMapRequired,MapReads,MapReadStatus;
 UINT64 StaleMapKey,ProbeAllocationAddress,ProbeAllocationStatus,StaleStatus;
 UINT64 FreshMapKey,FreshStatus,EbsAttempts,EbsSucceeded,BeforeExitEvents,ExitEvents,ExitFailedEvents;
 UINT64 BeforeExitDaif,ExitEventDaif,TimerCallbacks,CallbackTpl,CallbackIrqEnabled;
 UINT64 PeriodSetStatus,PeriodGetStatus,EffectivePeriod,WaitStart,WaitEnd,WaitIterations;
 UINT64 CpuDisableBefore,CpuDisableAfter,TimerSetBefore,TimerSetAfter;
 UINT64 TimerStopBefore,TimerStopAfter,TimerStopSuccessBefore,TimerStopSuccessAfter;
 UINT64 IrqBefore,IrqAfter,NotifyBefore,NotifyAfter,TimerEffectiveAfter;
 UINT64 PostDaif,PostVbar,PostSystemCrc,PostRuntimeCrc,BootTableZero;
 UINT64 SystemCleared,QuietStart,QuietEnd,QuietIterations,LateIrq,LateNotify,LateCallbacks;
 UINT64 ParentTerminalEntered,ParentTimerQuiet,ParentCpuMasked,ParentFinalFlags;
 UINT64 MapAllocationAddress,MapAllocationPages,MapGuardBytes,MapGuardBefore,MapGuardAfter;
 UINT64 ExitFailDaif,FirstAttemptStarted,TerminalReturned,QuietValid,FreshAttempt1Status,FreshAttempt2Status;
 UINT64 DescriptorStrideVerified,MapContainsChild,MapContainsParent,MapContainsBuffer;
 UINT64 MapContainsRecord,MapContainsRuntimeDriver,RuntimeDriverBase,RuntimeDriverSize;
 UINT64 ReservedHeader[128-124];
 S7P_EBS_MAP_SAMPLE Samples[S7P_EBS_SAMPLE_COUNT];
 UINT64 Reserved[256];
} S7P_EBS_RECORD;
STATIC_ASSERT(OFFSET_OF(S7P_EBS_RECORD,Samples)==1024,"EBS header ABI");
STATIC_ASSERT(OFFSET_OF(S7P_EBS_RECORD,Reserved)==2048,"EBS reserved ABI");
STATIC_ASSERT(sizeof(S7P_EBS_RECORD)==4096,"EBS record ABI");

typedef VOID (EFIAPI *S7P_EBS_TERMINAL)(S7P_EBS_RECORD *Record,EFI_STATUS Status);
// Terminal is NORETURN in behavior. It may read/write only already-owned RAM,
// existing FB, counter/system registers and the proven timer/GIC windows.
// It MUST NOT use BS, UefiLib/Print, GOP/ConOut, allocation, unload or old VBAR.
// On success child writes post-exit evidence before calling Terminal. On an
// ordinary pre-exit failure, Terminal is also called without more BS calls.
// If Terminal returns, child records failure, masks I and loops forever.

typedef struct {
 UINT64 Magic,Version,Size,Crc32;
 EFI_HANDLE ParentImageHandle,ChildImageHandle;
 EFI_SYSTEM_TABLE *SystemTable;
 EFI_RUNTIME_ARCH_PROTOCOL *RuntimeArch;
 EFI_TIMER_ARCH_PROTOCOL *Timer;
 EFI_CPU_ARCH_PROTOCOL *Cpu;
 S7P_EBS_RECORD *Record;
 UINT64 ParentImageBase,ParentImageSize,ChildImageBase,ChildImageSize;
 UINT64 RuntimeDriverBase,RuntimeDriverSize;
 UINT64 Frequency,FramebufferBase,FramebufferBytes,FramebufferStride;
 UINT64 FramebufferWidth,FramebufferHeight;
 CONST volatile UINT64 *CpuDisableCalls,*TimerSetCalls,*TimerStopCalls,*TimerStopSuccess;
 CONST volatile UINT64 *IrqEntries,*NotifyCalls,*TimerEffectivePeriod;
 S7P_EBS_TERMINAL Terminal;
 UINT64 Reserved[1];
} S7P_EBS_HANDOFF;
STATIC_ASSERT(sizeof(S7P_EBS_HANDOFF)==256,"EBS handoff ABI");
#endif
