/** @file CPU-only resident architecture. No GIC or timer protocol publication.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pCpuInternal.h"
#include <Library/CacheMaintenanceLib.h>

STATIC S7P_CPU_RECORD *mRecord;
STATIC S7P_CPU_FATAL_SINK mSink;
STATIC EFI_CPU_INTERRUPT_HANDLER mHandlers[4];
STATIC UINTN mDepth;
STATIC EFI_EXCEPTION_TYPE mTypeStack[2];
STATIC BOOLEAN mOwnedPermit;
STATIC S7P_CPU_SYNC_FILTER mSyncFilter;
STATIC BOOLEAN mProbeSeen, mProbeFrameValid;
#ifdef S7P_CPU_HOST_TEST
extern UINT64 S7pHostCpuStackCanary[S7P_CPU_STACK_CANARY_WORDS];
#define CANARY_WORDS S7pHostCpuStackCanary
#else
#define CANARY_WORDS ((volatile UINT64 *)(UINTN)S7P_CPU_STACK_BASE)
#endif
STATIC EFI_CPU_ARCH_PROTOCOL mCpu;
extern UINT8 Stage6AsyncSeededBegin[],Stage6AsyncSeededEnd[];

STATIC VOID Zero(VOID *P, UINTN N) { volatile UINT8 *B=P; while(N--!=0) *B++=0; }
STATIC VOID Copy(VOID *D, CONST VOID *S, UINTN N) {
  UINT8 *A=D; CONST UINT8 *B=S; while(N--!=0) *A++=*B++;
}
STATIC VOID Fail(UINT64 Code) { if(mRecord!=NULL && mRecord->FirstFailure==0) mRecord->FirstFailure=Code; }
STATIC BOOLEAN Live(VOID) { return mRecord!=NULL && mRecord->State>=S7pCpuResident && mRecord->State<=S7pCpuPublished; }
STATIC BOOLEAN ThisOk(EFI_CPU_ARCH_PROTOCOL *This) { return This==&mCpu && Live(); }
STATIC VOID Panic(UINT64 Code) {
  S7pCpuTerminalStop(Code);if(mSink!=NULL) {mSink(mRecord);}
  S7pCpuWaitForever();
}
STATIC BOOLEAN OwnedMayEnable(VOID) {
  return mDepth==1 && mTypeStack[0]==EXCEPT_AARCH64_IRQ && mOwnedPermit &&
    S7pTimerOwnedIrqMayEnable();
}
STATIC BOOLEAN IrqMask(BOOLEAN Mask) {
  UINT64 Before=S7pCpuRead(CpuRegDaif), After;
  if(!Mask && mDepth!=0 && !OwnedMayEnable()) {Panic(S7pCpuErrorUnexpected);return FALSE;}
  S7pCpuMaskIrq(Mask); After=S7pCpuRead(CpuRegDaif);
  mRecord->DaifLast=After;
  if((After&~S7P_CPU_IRQ_MASK)!=(Before&~S7P_CPU_IRQ_MASK) ||
      ((After&S7P_CPU_IRQ_MASK)!=0)!=Mask) {
    mRecord->MaskReadbackFailure++; Fail(S7pCpuErrorIrqMask);
    S7pCpuMaskIrq(TRUE); return FALSE;
  }
  if(!Mask && mDepth==1)S7pTimerOwnedIrqEnabled();
  return TRUE;
}
STATIC EFI_STATUS EFIAPI Flush(EFI_CPU_ARCH_PROTOCOL *This, EFI_PHYSICAL_ADDRESS Start,
 UINT64 Length, EFI_CPU_FLUSH_TYPE Type) {
  UINT64 Line,End,First,Last;
  if(!ThisOk(This)) return EFI_INVALID_PARAMETER;
  mRecord->FlushCalls++;
  if(Type>EfiCpuFlushTypeInvalidate || Length>MAX_UINT64-Start || Length>MAX_UINTN)
    return EFI_INVALID_PARAMETER;
  if(Length==0) return EFI_SUCCESS;
  // Only normal cacheable RW RAM is approved in the fixed Stage6a map.
  // Validate the extra boundary lines touched by CacheMaintenanceLib too.
  Line=4ULL<<((S7pCpuRead(CpuRegCtr)>>16)&15);End=Start+Length;
  if(Line>2048 || Length>S7P_CPU_CACHE_MAX_LENGTH || End>MAX_UINT64-(Line-1))
    return EFI_UNSUPPORTED;
  First=Start&~(Line-1);Last=(End+Line-1)&~(Line-1);
  if(Last<First || Last-First>S7P_CPU_CACHE_MAX_LENGTH ||
      !((First>=0xC0000000ULL && Last<=0xCE000000ULL) ||
        (First>=0xCF020000ULL && Last<=0xCF030000ULL)))return EFI_UNSUPPORTED;
  switch(Type) {
  case EfiCpuFlushTypeWriteBack: WriteBackDataCacheRange((VOID *)(UINTN)Start,(UINTN)Length);mRecord->CacheWriteback++;break;
  case EfiCpuFlushTypeInvalidate: InvalidateDataCacheRange((VOID *)(UINTN)Start,(UINTN)Length);mRecord->CacheInvalidate++;break;
  case EfiCpuFlushTypeWriteBackInvalidate: WriteBackInvalidateDataCacheRange((VOID *)(UINTN)Start,(UINTN)Length);mRecord->CacheWritebackInvalidate++;break;
  default:return EFI_INVALID_PARAMETER;
  }
  return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Enable(EFI_CPU_ARCH_PROTOCOL *This) {
  if(!ThisOk(This)) return EFI_INVALID_PARAMETER;
  mRecord->EnableCalls++;
  if(mRecord->State<S7pCpuPublicationArmed)return EFI_NOT_READY;
  if(mDepth!=0 && !OwnedMayEnable()) {Panic(S7pCpuErrorUnexpected);return EFI_DEVICE_ERROR;}
  return IrqMask(FALSE)?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
STATIC EFI_STATUS EFIAPI Disable(EFI_CPU_ARCH_PROTOCOL *This) {
  if(!ThisOk(This)) return EFI_INVALID_PARAMETER;
  mRecord->DisableCalls++;
  return IrqMask(TRUE)?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
STATIC EFI_STATUS EFIAPI State(EFI_CPU_ARCH_PROTOCOL *This, BOOLEAN *Enabled) {
  if(!ThisOk(This) || Enabled==NULL) return EFI_INVALID_PARAMETER;
  mRecord->StateCalls++;mRecord->DaifLast=S7pCpuRead(CpuRegDaif);
  *Enabled=(mRecord->DaifLast&S7P_CPU_IRQ_MASK)==0;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Init(EFI_CPU_ARCH_PROTOCOL *This, EFI_CPU_INIT_TYPE Type) {
  (VOID)Type;if(!ThisOk(This))return EFI_INVALID_PARAMETER;
  mRecord->InitCalls++;return EFI_UNSUPPORTED;
}
STATIC EFI_STATUS EFIAPI Register(EFI_CPU_ARCH_PROTOCOL *This, EFI_EXCEPTION_TYPE Type,
 EFI_CPU_INTERRUPT_HANDLER Handler) {
  UINT64 Daif;EFI_STATUS Status=EFI_SUCCESS;
  if(!ThisOk(This))return EFI_INVALID_PARAMETER;
  mRecord->RegisterCalls++;
  if(Type<0 || Type>3)return EFI_UNSUPPORTED;
  Daif=S7pCpuRead(CpuRegDaif);
  if(!IrqMask(TRUE)) return EFI_DEVICE_ERROR;
  if(Handler!=NULL && mHandlers[Type]!=NULL)Status=EFI_ALREADY_STARTED;
  else if(Handler==NULL && mHandlers[Type]==NULL)Status=EFI_INVALID_PARAMETER;
  else mHandlers[Type]=Handler;
  // Registration cannot newly enable an originally masked IRQ path.
  if((Daif&S7P_CPU_IRQ_MASK)==0 && !IrqMask(FALSE))return EFI_DEVICE_ERROR;
  return Status;
}
STATIC EFI_STATUS EFIAPI GetTimer(EFI_CPU_ARCH_PROTOCOL *This, UINT32 Index,
 UINT64 *Value, UINT64 *Period) {
  (VOID)Period;if(!ThisOk(This))return EFI_INVALID_PARAMETER;
  mRecord->TimerCalls++;
  if(Value==NULL)return EFI_INVALID_PARAMETER;
  if(mCpu.NumberOfTimers==0)return EFI_UNSUPPORTED;
  if(Index>=mCpu.NumberOfTimers)return EFI_INVALID_PARAMETER;
  return EFI_UNSUPPORTED;
}
STATIC EFI_STATUS EFIAPI Memory(EFI_CPU_ARCH_PROTOCOL *This, EFI_PHYSICAL_ADDRESS Base,
 UINT64 Length, UINT64 Attributes) {
  UINT64 Cache=Attributes&0x1FULL;
  if(!ThisOk(This))return EFI_INVALID_PARAMETER;
  mRecord->MemoryCalls++;
  if(Length==0 || Length>MAX_UINT64-Base || (Cache!=0 && (Cache&(Cache-1))!=0))
    return EFI_INVALID_PARAMETER;
  // No page-table or GCD mutation is implemented in this CPU-only stage.
  // Core memory-protection/heap-guard PCDs MUST be zero; any call is a failed gate.
  Fail(S7pCpuErrorUnsupportedMemory);return EFI_UNSUPPORTED;
}
STATIC EFI_CPU_ARCH_PROTOCOL mCpu={Flush,Enable,Disable,State,Init,Register,GetTimer,Memory,0,2048};

EFI_STATUS EFIAPI S7pCpuInstallResident(S7P_CPU_RECORD *Record, S7P_CPU_FATAL_SINK Sink) {
  UINT64 Cwg;UINTN I;
#ifdef S7P_CPU_HOST_TEST
  if(Record==NULL || mRecord!=NULL)return EFI_INVALID_PARAMETER;
#else
  if((UINTN)Record!=S7P_CPU_ADDRESS || mRecord!=NULL)return EFI_INVALID_PARAMETER;
#endif
  mRecord=Record;Zero(Record,sizeof(*Record));mSink=Sink;
  Record->Magic=S7P_CPU_MAGIC;Record->Version=S7P_CPU_VERSION;Record->Size=sizeof(*Record);
  if(!S7pCpuPrepareValidate()) {Fail(S7pCpuErrorPreparation);return EFI_NOT_READY;}
  Record->PrepareOutcome=S7pHandoffSourceVerified;
  Record->PrepFreshVerified=1;Record->Flags|=S7P_CPU_F_PREPARED;
  Record->CurrentEl=S7pCpuRead(CpuRegEl)>>2;
  Record->Spsel=S7pCpuRead(CpuRegSpSel);Record->Cpacr=S7pCpuRead(CpuRegCpacr);
  Record->Sctlr=S7pCpuRead(CpuRegSctlr);Record->DaifBeforeInstall=S7pCpuRead(CpuRegDaif);
  Record->PrepublishVbar=S7pCpuRead(CpuRegVbar);Record->OriginalSpEl0=S7pCpuRead(CpuRegSpEl0);
  Record->ResidentVbar=(UINTN)S7pCpuVectors;
  Record->ResidentStackBase=S7P_CPU_STACK_BASE;Record->ResidentStackTop=S7P_CPU_STACK_TOP;
  // EL1h only. FPEN must allow vector saves; SVE/SME access is disabled so the
  // 128-bit Q frame cannot truncate any enabled scalable architectural state.
  if(Record->CurrentEl!=1 || Record->Spsel!=1 || (Record->Sctlr&1)==0 ||
      ((Record->Cpacr>>20)&3)!=3 || (Record->Cpacr&((3ULL<<16)|(3ULL<<24)))!=0 ||
      Record->DaifBeforeInstall!=0x3C0 || Record->PrepublishVbar==0 ||
      (Record->PrepublishVbar&0x7FF)!=0 || (Record->ResidentVbar&0x7FF)!=0 ||
      (UINTN)S7pCpuVectorsEnd-(UINTN)S7pCpuVectors!=2048) {
    Fail(S7pCpuErrorContext);return EFI_UNSUPPORTED;
  }
  Cwg=(S7pCpuRead(CpuRegCtr)>>24)&15;
  if(Cwg!=0) mCpu.DmaBufferAlignment=(UINT32)(4ULL<<Cwg);
  Record->StackCanaryExpected=S7P_CPU_STACK_CANARY;
  for(I=0;I<S7P_CPU_STACK_CANARY_WORDS;I++)CANARY_WORDS[I]=S7P_CPU_STACK_CANARY;
  S7pCpuWrite(CpuRegSpEl0,S7P_CPU_STACK_TOP);
  Record->StackReadback=S7pCpuRead(CpuRegSpEl0);
  if(Record->StackReadback!=S7P_CPU_STACK_TOP) {
    S7pCpuWrite(CpuRegSpEl0,Record->OriginalSpEl0);Fail(S7pCpuErrorVector);
    if(S7pCpuRead(CpuRegSpEl0)!=Record->OriginalSpEl0) {
      Record->State=S7pCpuResident;S7pCpuTerminalStop(S7pCpuErrorRollback);
      if(mSink!=NULL) {mSink(Record);}
      S7pCpuWaitForever();
    }
    return EFI_DEVICE_ERROR;
  }
  Record->Flags|=S7P_CPU_F_STACK;
  S7pCpuWrite(CpuRegVbar,Record->ResidentVbar);
  Record->VectorReadback=S7pCpuRead(CpuRegVbar);Record->DaifAfterInstall=S7pCpuRead(CpuRegDaif);
  if(Record->VectorReadback!=Record->ResidentVbar || Record->DaifAfterInstall!=0x3C0) {
    // Do not return an error while VBAR could still refer to unloadable code.
    S7pCpuWrite(CpuRegVbar,Record->PrepublishVbar);
    S7pCpuWrite(CpuRegSpEl0,Record->OriginalSpEl0);
    Fail(S7pCpuErrorVector);
    if(S7pCpuRead(CpuRegVbar)!=Record->PrepublishVbar ||
       S7pCpuRead(CpuRegSpEl0)!=Record->OriginalSpEl0) {
      Record->State=S7pCpuResident;S7pCpuTerminalStop(S7pCpuErrorRollback);
      if(mSink!=NULL) {mSink(Record);}
      S7pCpuWaitForever();
    }
    return EFI_DEVICE_ERROR;
  }
  Record->Flags|=S7P_CPU_F_VECTOR;Record->State=S7pCpuResident;return EFI_SUCCESS;
}
EFI_CPU_ARCH_PROTOCOL *EFIAPI S7pCpuGetProtocol(VOID) {return Live()?&mCpu:NULL;}
BOOLEAN EFIAPI S7pCpuCheckResident(VOID) {
  UINTN I;
  if(mRecord==NULL)return FALSE;
  mRecord->StackCanaryVerified=0;
  if(S7pCpuRead(CpuRegVbar)!=mRecord->ResidentVbar ||
      S7pCpuRead(CpuRegSpEl0)!=S7P_CPU_STACK_TOP)return FALSE;
  for(I=0;I<S7P_CPU_STACK_CANARY_WORDS;I++) {
    if(CANARY_WORDS[I]!=S7P_CPU_STACK_CANARY) {mRecord->StackCanaryVerified=0;Fail(S7pCpuErrorContext);return FALSE;}
  }
  mRecord->StackCanaryVerified=1;return TRUE;
}
EFI_STATUS EFIAPI S7pCpuBeginPublication(VOID) {
  if(mRecord==NULL || mRecord->State!=S7pCpuResident || mDepth!=0 ||
      mRecord->FirstFailure!=0 || mRecord->MemoryCalls!=0 ||
      mRecord->ContextProbePassed!=1 || !S7pCpuCheckResident() ||
      S7pCpuRead(CpuRegVbar)!=mRecord->ResidentVbar ||
      S7pCpuRead(CpuRegSpEl0)!=S7P_CPU_STACK_TOP || S7pCpuRead(CpuRegDaif)!=0x3C0 ||
      (S7pCpuRead(CpuRegTimerCtl)&3)!=2)return EFI_NOT_READY;
  // Last full quiet scan is after the resident BRK proof and immediately before
  // irreversible publication. The temporary guarded window returns to the
  // resident VBAR; its C closure is integer-only with all DAIF masked.
  if(!S7pCpuPrepareValidate() || !S7pCpuCheckResident()) {
    Fail(S7pCpuErrorPreparation);return EFI_NOT_READY;
  }
  mRecord->PrepFreshVerified=2;
  if(!S7pCpuPrepareSeal())return EFI_NOT_READY;
  mRecord->PublishArmed=1;mRecord->Flags|=S7P_CPU_F_PUBLICATION_SEALED;
  mRecord->State=S7pCpuPublicationArmed;return EFI_SUCCESS;
}
EFI_STATUS EFIAPI S7pCpuObservePublication(VOID) {
  if(mRecord==NULL || mRecord->State!=S7pCpuPublicationArmed)return EFI_NOT_READY;
  mRecord->PublishObserved=1;mRecord->Flags|=S7P_CPU_F_PUBLICATION_OBSERVED;
  mRecord->State=S7pCpuPublished;return EFI_SUCCESS;
}
EFI_STATUS EFIAPI S7pCpuRollbackBeforePublication(VOID) {
  UINTN R;
  if(mRecord==NULL || (mRecord->State!=S7pCpuResident && mRecord->State!=S7pCpuUninitialized) ||
      mRecord->PublishArmed!=0 || mDepth!=0)
    return EFI_ACCESS_DENIED;
  mRecord->PrepublishRollback=1;
  if(!IrqMask(TRUE))return EFI_DEVICE_ERROR;
  // Early validation failure may precede saving these registers, but has not
  // installed resident state. Never write an unknown VBAR zero in that case.
  if(mRecord->PrepublishVbar!=0) {
    S7pCpuWrite(CpuRegVbar,mRecord->PrepublishVbar);
    S7pCpuWrite(CpuRegSpEl0,mRecord->OriginalSpEl0);
    if(S7pCpuRead(CpuRegVbar)!=mRecord->PrepublishVbar ||
       S7pCpuRead(CpuRegSpEl0)!=mRecord->OriginalSpEl0) {
      Fail(S7pCpuErrorRollback);return EFI_DEVICE_ERROR;
    }
  }
  R=S7pCpuPrepareRollback();
  if(R!=S7pHandoffFailedRestored && R!=S7pHandoffInconclusive) {
    Fail(S7pCpuErrorRollback);return EFI_DEVICE_ERROR;
  }
  mRecord->Flags|=S7P_CPU_F_ROLLBACK_VERIFIED;mRecord->State=S7pCpuRolledBack;
  return EFI_SUCCESS;
}
BOOLEAN EFIAPI S7pCpuTerminalStop(UINT64 Code) {
  UINT64 Ctl;
  if(mRecord==NULL)return FALSE;
  Fail(Code);mRecord->State=S7pCpuTerminal;mRecord->FatalCode=Code;
  mRecord->Flags&=~(S7P_CPU_F_TERMINAL_MASKED|S7P_CPU_F_TERMINAL_SOURCE_STOPPED);
  S7pCpuMaskIrq(TRUE);mRecord->DaifLast=S7pCpuRead(CpuRegDaif);
  if((mRecord->DaifLast&S7P_CPU_IRQ_MASK)!=0)mRecord->Flags|=S7P_CPU_F_TERMINAL_MASKED;
  S7pCpuWrite(CpuRegTimerCtl,2);Ctl=S7pCpuRead(CpuRegTimerCtl);
  if((Ctl&3)==2)mRecord->Flags|=S7P_CPU_F_TERMINAL_SOURCE_STOPPED;
  return (mRecord->Flags&(S7P_CPU_F_TERMINAL_MASKED|S7P_CPU_F_TERMINAL_SOURCE_STOPPED))==
    (S7P_CPU_F_TERMINAL_MASKED|S7P_CPU_F_TERMINAL_SOURCE_STOPPED);
}
STATIC BOOLEAN Pattern(EFI_SYSTEM_CONTEXT_AARCH64 *F) {
  UINTN I;UINT64 Pair[2],Expected;
  if(F->X18!=0x18C618C6ULL || F->FPSR!=0x8000000 ||
      *(CONST UINT64 *)((CONST UINT8 *)F+S7P_CPU_FRAME_FPCR)!=0x400000)return FALSE;
  for(I=0;I<32;I++) {
    Expected=0x0101010101010101ULL*(0x80+I);
    Copy(Pair,(CONST UINT8 *)F+0x100+I*16,sizeof(Pair));
    if(Pair[0]!=Expected || Pair[1]!=Expected)return FALSE;
  }
  return TRUE;
}
EFI_STATUS EFIAPI S7pCpuSetSyncFaultFilter(S7P_CPU_SYNC_FILTER Filter) {
  if(Filter==NULL || mSyncFilter!=NULL || mDepth!=0 || mRecord==NULL ||
      mRecord->State!=S7pCpuPublished || (S7pCpuRead(CpuRegDaif)&0x80)==0)
    return EFI_ACCESS_DENIED;
  mSyncFilter=Filter;return EFI_SUCCESS;
}
UINTN EFIAPI S7pCpuExceptionDepth(VOID) {return mDepth;}
BOOLEAN EFIAPI S7pCpuOwnedIrqPermit(BOOLEAN EnablePermit) {
  if(!EnablePermit) {
    if((S7pCpuRead(CpuRegDaif)&0x80)==0)return FALSE;
    mOwnedPermit=FALSE;return TRUE;
  }
  if(mDepth!=1 || mTypeStack[0]!=EXCEPT_AARCH64_IRQ || mOwnedPermit ||
      mRecord==NULL || mRecord->State!=S7pCpuPublished ||
      (S7pCpuRead(CpuRegDaif)&0x80)==0 || !S7pTimerOwnedIrqMayEnable())return FALSE;
  mOwnedPermit=TRUE;return TRUE;
}
EFI_STATUS EFIAPI S7pCpuAsyncProbeArm(BOOLEAN Arm) {
  if(mRecord==NULL || mRecord->State!=S7pCpuPublished || mDepth!=0 ||
      (S7pCpuRead(CpuRegDaif)&0x80)==0)return EFI_NOT_READY;
  if(Arm && mRecord->AsyncProbeArmed!=0)return EFI_ALREADY_STARTED;
  mRecord->AsyncProbeArmed=Arm?1:0;return EFI_SUCCESS;
}
VOID EFIAPI S7pCpuExceptionDispatch(EFI_EXCEPTION_TYPE Type, EFI_SYSTEM_CONTEXT Context) {
  EFI_SYSTEM_CONTEXT_AARCH64 *F=Context.SystemContextAArch64;
  UINT64 *Fpcr;
  if(mRecord==NULL || F==NULL) {S7pCpuMaskIrq(TRUE);S7pCpuWaitForever();return;}
  Fpcr=(UINT64 *)((UINT8 *)F+S7P_CPU_FRAME_FPCR);mDepth++;
  if(mDepth<=2)mTypeStack[mDepth-1]=Type;
  mRecord->LastException=(UINT64)Type;mRecord->LastEsr=F->ESR;mRecord->LastFar=F->FAR;
  mRecord->LastElr=F->ELR;mRecord->LastSpsr=F->SPSR;mRecord->LastFpcr=*Fpcr;
  if(Type==0)mRecord->SyncEntries++;else if(Type==1)mRecord->IrqEntries++;
  else if(Type==2)mRecord->FiqEntries++;else if(Type==3)mRecord->SerrorEntries++;
  // Only the precise single-use synchronous access descriptor may recover at
  // depth2. This does not grant IRQ enable/nesting permission at depth2.
  if(Type==EXCEPT_AARCH64_SYNCHRONOUS_EXCEPTIONS && mDepth<=2 &&
      mSyncFilter!=NULL && mSyncFilter(F)) {mDepth--;return;}
  if(mDepth>1) {
    mRecord->FatalDepth=mDepth;mRecord->NestedEntries++;Fail(S7pCpuErrorNested);
    mRecord->State=S7pCpuTerminal;mRecord->FatalCode=S7pCpuErrorNested;
    Copy(&mRecord->FatalContext,F,sizeof(*F));mRecord->FatalFpcr=*Fpcr;
    S7pCpuMaskIrq(TRUE);S7pCpuWaitForever();return;
  }
  if(Type>=0 && Type<4 && mHandlers[Type]!=NULL) {
    mRecord->HandlerCalls++;mHandlers[Type](Type,Context);
    if(Type==EXCEPT_AARCH64_IRQ && mRecord->AsyncProbeArmed!=0) {
      if(F->ELR<(UINTN)Stage6AsyncSeededBegin || F->ELR>=(UINTN)Stage6AsyncSeededEnd ||
          !S7pTimerAsyncTailSafe() || !Pattern(F)) {
        mRecord->AsyncProbeFailures++;Panic(S7pCpuErrorContext);return;
      }
      mRecord->AsyncPatternFrames++;
      Copy(&mRecord->AsyncContext,F,sizeof(*F));mRecord->AsyncFpcr=*Fpcr;
      mRecord->AsyncFrameAddress=(UINTN)F;mRecord->AsyncFrameSequence=mRecord->IrqEntries;
      mRecord->AsyncClobberCount++;S7pCpuClobberFpState();
    }
    mDepth--;return;
  }
  mRecord->FatalDepth=mDepth;mRecord->UnexpectedEntries++;
  Copy(&mRecord->FatalContext,F,sizeof(*F));mRecord->FatalFpcr=*Fpcr;
  Panic(S7pCpuErrorUnexpected);
}
STATIC VOID EFIAPI ProbeHandler(EFI_EXCEPTION_TYPE Type, EFI_SYSTEM_CONTEXT Context) {
  EFI_SYSTEM_CONTEXT_AARCH64 *F=Context.SystemContextAArch64;
  UINTN I;UINT64 Pattern,Pair[2];
  if(Type!=0 || F->ELR!=(UINTN)S7pCpuProbeInstruction || (F->ESR>>26)!=0x3C ||
      (F->ESR&0xFFFF)!=S7P_CPU_BRK_IMM) {
    mRecord->UnexpectedEntries++;S7pCpuTerminalStop(S7pCpuErrorUnexpected);
    if(mSink!=NULL) {mSink(mRecord);}
    S7pCpuWaitForever();return;
  }
  mProbeSeen=TRUE;mProbeFrameValid=F->X18==0x18C618C6ULL && F->FPSR==0x8000000 &&
    *(CONST UINT64 *)((CONST UINT8 *)F+S7P_CPU_FRAME_FPCR)==0x400000;
  for(I=0;I<32;I++) {
    Pattern=0x0101010101010101ULL*(0x80+I);
    Copy(Pair,(CONST UINT8 *)F+0x100+I*16,sizeof(Pair));
    if(Pair[0]!=Pattern || Pair[1]!=Pattern)mProbeFrameValid=FALSE;
  }
  F->ELR+=4;S7pCpuClobberFpState();
}
BOOLEAN EFIAPI S7pCpuRunContextProbe(VOID) {
  EFI_STATUS Status;BOOLEAN AssemblyOk;
  if(mRecord==NULL || mRecord->State!=S7pCpuResident || mRecord->ContextProbeCalls!=0)return FALSE;
  mRecord->ContextProbeCalls++;mProbeSeen=FALSE;mProbeFrameValid=FALSE;
  Status=Register(&mCpu,0,ProbeHandler);if(EFI_ERROR(Status))return FALSE;
  AssemblyOk=S7pCpuProbeAssembly();Status=Register(&mCpu,0,NULL);
  if(AssemblyOk && mProbeSeen && mProbeFrameValid && !EFI_ERROR(Status) &&
      mRecord->UnexpectedEntries==0 && mRecord->NestedEntries==0 && S7pCpuCheckResident()) {
    mRecord->ContextProbePassed=1;return TRUE;
  }
  Fail(S7pCpuErrorContext);return FALSE;
}
