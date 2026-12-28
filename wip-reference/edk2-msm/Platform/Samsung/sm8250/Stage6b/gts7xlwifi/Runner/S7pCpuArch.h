/** @file Resident EL1 CPU architectural protocol, CPU-only Stage6a.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_CPU_ARCH_H
#define S7P_CPU_ARCH_H
#include <Uefi.h>
#include <Protocol/Cpu.h>
#include <Protocol/DebugSupport.h>
#include "S7pCpuPrepare.h"
#define S7P_CPU_MAGIC 0x3141504350375354ULL
#define S7P_CPU_VERSION 1ULL
#define S7P_CPU_ADDRESS 0xCF025000ULL
#define S7P_CPU_STACK_BASE 0xCF026000ULL
#define S7P_CPU_STACK_TOP 0xCF02E000ULL
#define S7P_CPU_FRAME_SIZE 0x330
#define S7P_CPU_FRAME_FPCR 0x328
#define S7P_CPU_IRQ_MASK 0x80ULL
#define S7P_CPU_CACHE_MAX_LENGTH 0x20000ULL
#define S7P_CPU_BRK_IMM 0x7361
#define S7P_CPU_STACK_CANARY 0xC661C661C661C661ULL
#define S7P_CPU_STACK_CANARY_WORDS 8

enum { S7pCpuUninitialized=0, S7pCpuResident=1, S7pCpuPublicationArmed=2,
  S7pCpuPublished=3, S7pCpuRolledBack=4, S7pCpuTerminal=5 };
enum { S7pCpuErrorNone=0, S7pCpuErrorState=1, S7pCpuErrorPreparation=2,
  S7pCpuErrorContext=3, S7pCpuErrorVector=4, S7pCpuErrorIrqMask=5,
  S7pCpuErrorUnexpected=6, S7pCpuErrorNested=7, S7pCpuErrorUnsupportedMemory=8,
  S7pCpuErrorRollback=9, S7pCpuErrorSourceStop=10 };
#define S7P_CPU_F_PREPARED (1ULL<<0)
#define S7P_CPU_F_VECTOR (1ULL<<1)
#define S7P_CPU_F_STACK (1ULL<<2)
#define S7P_CPU_F_PUBLICATION_SEALED (1ULL<<3)
#define S7P_CPU_F_PUBLICATION_OBSERVED (1ULL<<4)
#define S7P_CPU_F_TERMINAL_MASKED (1ULL<<5)
#define S7P_CPU_F_TERMINAL_SOURCE_STOPPED (1ULL<<6)
#define S7P_CPU_F_ROLLBACK_VERIFIED (1ULL<<7)

typedef struct {
  UINT64 Magic, Version, Size, State, FirstFailure, Flags;
  UINT64 PrepareOutcome, PrepublishVbar, ResidentVbar, OriginalSpEl0;
  UINT64 ResidentStackBase, ResidentStackTop, CurrentEl, Spsel, Cpacr, Sctlr;
  UINT64 DaifBeforeInstall, DaifAfterInstall, DaifLast;
  UINT64 EnableCalls, DisableCalls, StateCalls, FlushCalls, InitCalls;
  UINT64 RegisterCalls, TimerCalls, MemoryCalls;
  UINT64 SyncEntries, IrqEntries, FiqEntries, SerrorEntries;
  UINT64 UnexpectedEntries, NestedEntries, HandlerCalls;
  UINT64 LastException, LastEsr, LastFar, LastElr, LastSpsr, LastFpcr;
  UINT64 FatalCode, FatalDepth, PublishArmed, PublishObserved;
  UINT64 PrepublishRollback, VectorReadback, StackReadback, PrepFreshVerified;
  UINT64 CacheWriteback, CacheInvalidate, CacheWritebackInvalidate;
  UINT64 MaskReadbackFailure, ContextProbeCalls, ContextProbePassed;
  UINT64 StackCanaryExpected, StackCanaryVerified;
  UINT64 AsyncProbeArmed,AsyncClobberCount,AsyncPatternFrames,AsyncProbeFailures;
  UINT64 AsyncFrameAddress,AsyncFrameSequence;
  UINT64 ReservedHeader[2];
  EFI_SYSTEM_CONTEXT_AARCH64 FatalContext;
  UINT64 FatalFpcr;
  EFI_SYSTEM_CONTEXT_AARCH64 AsyncContext;
  UINT64 AsyncFpcr;
  UINT64 Reserved[244];
} S7P_CPU_RECORD;
STATIC_ASSERT (sizeof(EFI_SYSTEM_CONTEXT_AARCH64)==0x328, "pinned public context ABI");
STATIC_ASSERT (OFFSET_OF(EFI_SYSTEM_CONTEXT_AARCH64,X18)==0x90, "X18 ABI");
STATIC_ASSERT (OFFSET_OF(EFI_SYSTEM_CONTEXT_AARCH64,V0)==0x100, "SIMD ABI");
STATIC_ASSERT (OFFSET_OF(EFI_SYSTEM_CONTEXT_AARCH64,V31)==0x2F0, "SIMD last ABI");
STATIC_ASSERT (OFFSET_OF(EFI_SYSTEM_CONTEXT_AARCH64,ELR)==0x300, "ELR ABI");
STATIC_ASSERT (OFFSET_OF(EFI_SYSTEM_CONTEXT_AARCH64,FPSR)==0x310, "FPSR ABI");
STATIC_ASSERT (OFFSET_OF(S7P_CPU_RECORD,FatalContext)==512, "CPU header ABI");
STATIC_ASSERT (OFFSET_OF(S7P_CPU_RECORD,FatalFpcr)==512+0x328, "private FPCR ABI");
STATIC_ASSERT (OFFSET_OF(S7P_CPU_RECORD,AsyncContext)==1328,"async context ABI");
STATIC_ASSERT (OFFSET_OF(S7P_CPU_RECORD,AsyncFpcr)==2136,"async FPCR ABI");
STATIC_ASSERT (sizeof(S7P_CPU_RECORD)==4096, "CPU record ABI");

// Sink is an optional resident, preallocated direct framebuffer renderer. It
// must not call BootServices, protocols, allocation, Print, or enable interrupts.
typedef VOID (EFIAPI *S7P_CPU_FATAL_SINK)(CONST S7P_CPU_RECORD *Record);
EFI_STATUS EFIAPI S7pCpuInstallResident(S7P_CPU_RECORD *Record, S7P_CPU_FATAL_SINK Sink);
EFI_CPU_ARCH_PROTOCOL *EFIAPI S7pCpuGetProtocol(VOID);
// MUST be called immediately before installing the CPU protocol. Seals rollback
// before Core notification can call EnableInterrupt. Failed protocol installation
// is still sealed: it is not proof that Core has not retained the pointer.
EFI_STATUS EFIAPI S7pCpuBeginPublication(VOID);
EFI_STATUS EFIAPI S7pCpuObservePublication(VOID);
EFI_STATUS EFIAPI S7pCpuRollbackBeforePublication(VOID);
// No BS calls are permitted after this terminal operation. Resident VBAR and
// stack remain installed. TRUE proves I masked and CNTV low control 2 read back.
BOOLEAN EFIAPI S7pCpuTerminalStop(UINT64 Code);
VOID EFIAPI S7pCpuExceptionDispatch(EFI_EXCEPTION_TYPE Type, EFI_SYSTEM_CONTEXT Context);
BOOLEAN EFIAPI S7pCpuRunContextProbe(VOID);
BOOLEAN EFIAPI S7pCpuCheckResident(VOID);
EFI_STATUS EFIAPI S7pCpuAsyncProbeArm(BOOLEAN Arm);
#endif
