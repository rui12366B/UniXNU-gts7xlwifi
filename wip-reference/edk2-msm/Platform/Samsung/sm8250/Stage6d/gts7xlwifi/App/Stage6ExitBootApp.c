/** @file Real UEFI loader handoff probe. EBS success never returns to firmware.
  No Windows code is executed; no virtual-address switch is attempted.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pExitBootMemory.h"
#include <Protocol/LoadedImage.h>
#include <Guid/EventGroup.h>
#include <Guid/EventExitBootServiceFailed.h>

STATIC EFI_GUID mHandoffGuid=S7P_EBS_HANDOFF_GUID;
STATIC volatile S7P_EBS_RECORD *mR;
STATIC S7P_EBS_HANDOFF mH;
STATIC EFI_BOOT_SERVICES *mBs;
STATIC BOOLEAN mTrusted;
STATIC UINT64 Count(VOID){UINT64 V;__asm__ __volatile__("isb\n\tmrs %0,cntvct_el0":"=r"(V)::"memory");return V;}
STATIC UINT64 Frequency(VOID){UINT64 V;__asm__ __volatile__("mrs %0,cntfrq_el0":"=r"(V)::"memory");return V;}
STATIC UINT64 Daif(VOID){UINT64 V;__asm__ __volatile__("mrs %0,daif":"=r"(V)::"memory");return V;}
STATIC UINT64 Vbar(VOID){UINT64 V;__asm__ __volatile__("mrs %0,vbar_el1":"=r"(V)::"memory");return V;}
STATIC VOID Zero(VOID *P,UINTN N){volatile UINT8 *B=P;while(N--!=0)*B++=0;}
STATIC VOID Copy(VOID *D,CONST VOID *S,UINTN N){UINT8 *A=D;CONST UINT8 *B=S;while(N--!=0)*A++=*B++;}
STATIC UINT64 Shared(CONST volatile UINT64 *V){UINT64 N=*V;__asm__ __volatile__("dmb ishld":::"memory");return N;}
STATIC VOID Phase(UINT64 P){mR->State=P;__asm__ __volatile__("dsb sy":::"memory");}
STATIC VOID Forever(VOID){__asm__ __volatile__("msr daifset,#2\n\tdsb sy\n\tisb":::"memory");for(;;)__asm__ __volatile__("wfe":::"memory");}
STATIC VOID Finish(EFI_STATUS S,UINT64 Check){
 if(EFI_ERROR(S)){if(mR->FirstFailure==0)mR->FirstFailure=Check;mR->FailedAt=mR->State;Phase(S7pEbsFailed);}
 mR->FinalStatus=S;__asm__ __volatile__("dsb sy":::"memory");
 if(mTrusted)mH.Terminal((S7P_EBS_RECORD *)(UINTN)mR,S);
 mR->TerminalReturned=1;if(mR->FirstFailure==0)mR->FirstFailure=0xFFFF;
 mR->FinalStatus=EFI_ABORTED;Phase(S7pEbsFailed);Forever();
}
#define REQUIRE(C,N) do{if(!(C))Finish(EFI_COMPROMISED_DATA,(N));}while(0)
#define CHECK(C,B) do{REQUIRE((C),(B)+1);mR->Flags|=1ULL<<(B);}while(0)
STATIC VOID EFIAPI BeforeExit(EFI_EVENT Event,VOID *Context){
 volatile S7P_EBS_RECORD *R=Context;(VOID)Event;R->BeforeExitEvents++;R->BeforeExitDaif=Daif();
}
STATIC VOID EFIAPI OnExit(EFI_EVENT Event,VOID *Context){
 volatile S7P_EBS_RECORD *R=Context;(VOID)Event;R->ExitEvents++;R->ExitEventDaif=Daif();
}
STATIC VOID EFIAPI OnExitFailed(EFI_EVENT Event,VOID *Context){
 volatile S7P_EBS_RECORD *R=Context;(VOID)Event;R->ExitFailedEvents++;R->ExitFailDaif=Daif();
}
STATIC VOID EFIAPI Periodic(EFI_EVENT Event,VOID *Context){
 volatile S7P_EBS_RECORD *R=Context;EFI_TPL T;(VOID)Event;
 // This callback is valid only before the first ExitBootServices attempt.
 if(R->FirstAttemptStarted){R->TimerCallbacks++;return;}
 T=mBs->RaiseTPL(TPL_HIGH_LEVEL);R->CallbackTpl=T;mBs->RestoreTPL(T);
 R->CallbackIrqEnabled=(Daif()&0x80)==0;R->TimerCallbacks++;
}
STATIC BOOLEAN CounterBound(UINT64 Start,UINT64 Budget,UINT64 *Now){
 UINT64 D;*Now=Count();D=*Now-Start;return D<(1ULL<<63) && D<=Budget;
}
STATIC BOOLEAN MapGuards(VOID){
 UINT8 *P=(UINT8 *)(UINTN)mR->MapAddress;
 mR->MapGuardBefore=S7pEbsGuardValid(P-S7P_EBS_GUARD_SIZE,S7P_EBS_GUARD_SIZE);
 mR->MapGuardAfter=S7pEbsGuardValid(P+mR->MapCapacity,S7P_EBS_GUARD_SIZE);
 return mR->MapGuardBefore && mR->MapGuardAfter;
}
STATIC EFI_STATUS ReadMap(VOID){
 EFI_STATUS S;UINTN N=(UINTN)mR->MapCapacity,K=0,D=0;UINT32 V=0;
 mR->MapReads++;S=mBs->GetMemoryMap(&N,(VOID *)(UINTN)mR->MapAddress,&K,&D,&V);
 mR->MapReadStatus=S;mR->MapSize=N;mR->MapKey=K;mR->DescriptorSize=D;mR->DescriptorVersion=V;
 return S;
}
STATIC VOID ValidateMap(VOID){
 CHECK(MapGuards(),12);
 CHECK(S7pEbsValidateMap((S7P_EBS_RECORD *)(UINTN)mR,(VOID *)(UINTN)mR->MapAddress,
  (UINTN)mR->MapSize,(UINTN)mR->DescriptorSize,(UINT32)mR->DescriptorVersion,&mH),11);
 CHECK(mR->DescriptorStrideVerified==1,10);
 CHECK(mR->MapContainsRuntimeDriver==1,26);
}
STATIC VOID CountersBefore(VOID){
 mR->CpuDisableBefore=Shared(mH.CpuDisableCalls);mR->TimerSetBefore=Shared(mH.TimerSetCalls);
 mR->TimerStopBefore=Shared(mH.TimerStopCalls);mR->TimerStopSuccessBefore=Shared(mH.TimerStopSuccess);
 mR->IrqBefore=Shared(mH.IrqEntries);mR->NotifyBefore=Shared(mH.NotifyCalls);
}
STATIC VOID CountersAfter(VOID){
 mR->CpuDisableAfter=Shared(mH.CpuDisableCalls);mR->TimerSetAfter=Shared(mH.TimerSetCalls);
 mR->TimerStopAfter=Shared(mH.TimerStopCalls);mR->TimerStopSuccessAfter=Shared(mH.TimerStopSuccess);
 mR->IrqAfter=Shared(mH.IrqEntries);mR->NotifyAfter=Shared(mH.NotifyCalls);
 mR->TimerEffectiveAfter=Shared(mH.TimerEffectivePeriod);
}

EFI_STATUS EFIAPI Stage6ExitBootAppEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *St){
 S7P_EBS_HANDOFF *H=NULL,*Same=NULL;EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
 EFI_STATUS S;EFI_EVENT Event,TimerEvent;EFI_TPL Tpl;EFI_PHYSICAL_ADDRESS Page;
 UINTN N=0,K=0,D=0,Pages,Capacity,Attempt;UINT32 V=0,Crc=0;
 UINT64 Now=0,Start,Irqs,Ticks,Callbacks;UINT8 *P;
 mR=(VOID *)(UINTN)S7P_EBS_RECORD_ADDRESS;Zero((VOID *)(UINTN)mR,sizeof(*mR));
 mR->Magic=S7P_EBS_MAGIC;mR->Version=S7P_EBS_VERSION;mR->Size=sizeof(*mR);Phase(S7pEbsEntry);
 REQUIRE(St!=NULL && St->BootServices!=NULL,0x1001);mBs=St->BootServices;
 S=mBs->LocateProtocol(&mHandoffGuid,NULL,(VOID **)&H);
 REQUIRE(!EFI_ERROR(S) && H!=NULL && S7pEbsOwnedPool((UINTN)H,sizeof(*H)),0x1002);
 REQUIRE(S7pEbsHandoffValid(H,ImageHandle,St),0x1003);Copy(&mH,H,sizeof(mH));mTrusted=TRUE;
 CHECK(S7pEbsCrc32(&mH,sizeof(mH),OFFSET_OF(S7P_EBS_HANDOFF,Crc32),8)==mH.Crc32,0);
 S=mBs->HandleProtocol(mH.ParentImageHandle,&mHandoffGuid,(VOID **)&Same);
 REQUIRE(!EFI_ERROR(S) && Same==H,0x1004);
 S=mBs->HandleProtocol(ImageHandle,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);
 CHECK(!EFI_ERROR(S) && Loaded!=NULL && Loaded->ParentHandle==mH.ParentImageHandle &&
  Loaded->SystemTable==St && (UINTN)Loaded->ImageBase==mH.ChildImageBase &&
  Loaded->ImageSize==mH.ChildImageSize && Loaded->ImageCodeType==EfiLoaderCode &&
  Loaded->ImageDataType==EfiLoaderData,1);
 mR->ParentHandle=(UINTN)mH.ParentImageHandle;mR->ChildHandle=(UINTN)ImageHandle;
 mR->SystemTable=(UINTN)St;mR->BootServices=(UINTN)mBs;mR->RuntimeServices=(UINTN)St->RuntimeServices;
 mR->RuntimeArch=(UINTN)mH.RuntimeArch;mR->ParentImageBase=mH.ParentImageBase;mR->ParentImageSize=mH.ParentImageSize;
 mR->ChildImageBase=mH.ChildImageBase;mR->ChildImageSize=mH.ChildImageSize;
 mR->RuntimeDriverBase=mH.RuntimeDriverBase;mR->RuntimeDriverSize=mH.RuntimeDriverSize;
 mR->ChildCodeType=Loaded->ImageCodeType;mR->ChildDataType=Loaded->ImageDataType;
 mR->ProtocolMatched=1;mR->HandoffCrc=mH.Crc32;mR->InitialDaif=Daif();
 Tpl=mBs->RaiseTPL(TPL_HIGH_LEVEL);mBs->RestoreTPL(Tpl);mR->InitialTpl=Tpl;
 REQUIRE(Tpl==TPL_APPLICATION && mH.Frequency==Frequency(),0x1005);
 S=mBs->CalculateCrc32("123456789",9,&Crc);mR->CrcServiceStatus=S;mR->CrcServiceValue=Crc;
 CHECK(!EFI_ERROR(S) && Crc==0xCBF43926U,2);
 CHECK(S7pEbsTableValid(&St->Hdr,sizeof(*St),EFI_SYSTEM_TABLE_SIGNATURE),3);mR->SystemCrcBefore=St->Hdr.CRC32;
 CHECK(S7pEbsTableValid(&mBs->Hdr,sizeof(*mBs),EFI_BOOT_SERVICES_SIGNATURE),4);mR->BootCrcBefore=mBs->Hdr.CRC32;
 CHECK(St->RuntimeServices!=NULL && S7pEbsTableValid(&St->RuntimeServices->Hdr,sizeof(EFI_RUNTIME_SERVICES),EFI_RUNTIME_SERVICES_SIGNATURE),5);
 mR->RuntimeCrcBefore=St->RuntimeServices->Hdr.CRC32;mR->RuntimeAtEntry=mH.RuntimeArch->AtRuntime;
 CHECK(mH.RuntimeArch->AtRuntime==FALSE && mH.RuntimeArch->VirtualMode==FALSE,6);mR->RuntimePresent=1;Phase(S7pEbsValidated);
 // Register every event and allocate every persistent buffer before the first
 // EBS call. Group callbacks only store records, including after the first call.
 S=mBs->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,BeforeExit,(VOID *)(UINTN)mR,&gEfiEventBeforeExitBootServicesGuid,&Event);REQUIRE(!EFI_ERROR(S),0x1010);
 S=mBs->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,OnExit,(VOID *)(UINTN)mR,&gEfiEventExitBootServicesGuid,&Event);REQUIRE(!EFI_ERROR(S),0x1011);
 S=mBs->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,OnExitFailed,(VOID *)(UINTN)mR,&gEventExitBootServicesFailedGuid,&Event);REQUIRE(!EFI_ERROR(S),0x1012);
 S=mBs->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,Periodic,(VOID *)(UINTN)mR,&TimerEvent);REQUIRE(!EFI_ERROR(S),0x1013);
 S=mBs->SetTimer(TimerEvent,TimerPeriodic,S7P_EBS_PERIOD_100NS);REQUIRE(!EFI_ERROR(S),0x1014);
 S=mBs->GetMemoryMap(&N,NULL,&K,&D,&V);mR->InitialMapProbeStatus=S;mR->InitialMapRequired=N;
 REQUIRE(S==EFI_BUFFER_TOO_SMALL && N!=0 && D>=sizeof(EFI_MEMORY_DESCRIPTOR) && D<=S7P_EBS_MAX_DESCRIPTOR_SIZE && N<=S7P_EBS_MAP_MAX-8192,0x1015);
 Capacity=(N+8192+EFI_PAGE_MASK)&~(UINTN)EFI_PAGE_MASK;
 REQUIRE(Capacity<=S7P_EBS_MAP_MAX,0x1016);Pages=EFI_SIZE_TO_PAGES(Capacity+2*S7P_EBS_GUARD_SIZE);Page=0;
 S=mBs->AllocatePages(AllocateAnyPages,EfiLoaderData,Pages,&Page);REQUIRE(!EFI_ERROR(S) && S7pEbsOwnedPool(Page,Pages*EFI_PAGE_SIZE),0x1017);
 mR->MapAllocationAddress=Page;mR->MapAllocationPages=Pages;mR->MapAddress=Page+S7P_EBS_GUARD_SIZE;
 mR->MapCapacity=Capacity;mR->MapGuardBytes=S7P_EBS_GUARD_SIZE;
 P=(VOID *)(UINTN)mR->MapAddress;Zero(P,Capacity);S7pEbsFillGuard(P-S7P_EBS_GUARD_SIZE,S7P_EBS_GUARD_SIZE);S7pEbsFillGuard(P+Capacity,S7P_EBS_GUARD_SIZE);Phase(S7pEbsResources);
 // Source remains genuinely periodic until Core's first EBS call stops it.
 S=mH.Timer->SetTimerPeriod(mH.Timer,S7P_EBS_PERIOD_100NS);mR->PeriodSetStatus=S;REQUIRE(!EFI_ERROR(S),0x1020);
 S=mH.Timer->GetTimerPeriod(mH.Timer,&Now);mR->PeriodGetStatus=S;mR->EffectivePeriod=Now;
 REQUIRE(!EFI_ERROR(S) && Now==S7P_EBS_PERIOD_100NS,0x1021);
 Start=Count();mR->WaitStart=Start;
 while(mR->TimerCallbacks<3 && mR->WaitIterations<S7P_EBS_ITERATIONS && mR->FirstFailure==0){
  mR->WaitIterations++;if(!CounterBound(Start,mH.Frequency/2,&Now))break;
 }
 mR->WaitEnd=Count();CHECK(mR->FirstFailure==0 && mR->TimerCallbacks>=3 && mR->TimerCallbacks<32 &&
  mR->WaitEnd-Start<(1ULL<<63) && mR->WaitEnd-Start<=mH.Frequency/2,7);
 CHECK(mR->CallbackTpl==TPL_CALLBACK,8);CHECK(mR->CallbackIrqEnabled==1,9);Phase(S7pEbsEvents);
 S=ReadMap();REQUIRE(!EFI_ERROR(S),0x1030);ValidateMap();mR->StaleMapKey=mR->MapKey;Phase(S7pEbsMap);
 // A real allocated page changes Core's map key; this is the last allocation.
 Page=0;S=mBs->AllocatePages(AllocateAnyPages,EfiLoaderData,1,&Page);mR->ProbeAllocationStatus=S;mR->ProbeAllocationAddress=Page;
 REQUIRE(!EFI_ERROR(S) && S7pEbsOwnedPool(Page,EFI_PAGE_SIZE),0x1031);
 CountersBefore();mR->FirstAttemptStarted=1;CHECK(mR->FirstAttemptStarted==1,13);
 mR->EbsAttempts++;S=mBs->ExitBootServices(ImageHandle,(UINTN)mR->StaleMapKey);mR->StaleStatus=S;
 // Since first attempt may partly shut firmware down, no more service/protocol
 // calls except GetMemoryMap and ExitBootServices are permitted below.
 if(!EFI_ERROR(S)){mR->EbsSucceeded=1;Finish(EFI_COMPROMISED_DATA,0x1032);}
 CHECK(S==EFI_INVALID_PARAMETER,14);
 mR->RuntimeAfterStale=mH.RuntimeArch->AtRuntime;
 CHECK(mH.RuntimeArch->AtRuntime==FALSE && St->BootServices==mBs &&
  mBs->Hdr.Signature==EFI_BOOT_SERVICES_SIGNATURE && mR->ExitEvents==0,15);Phase(S7pEbsStale);
 for(Attempt=0;Attempt<2;Attempt++){
  S=ReadMap();REQUIRE(!EFI_ERROR(S),0x1040+Attempt);ValidateMap();
  mR->FreshMapKey=mR->MapKey;CHECK(mR->FreshMapKey!=mR->StaleMapKey,16);
  mR->EbsAttempts++;S=mBs->ExitBootServices(ImageHandle,(UINTN)mR->FreshMapKey);
  if(Attempt==0)mR->FreshAttempt1Status=S;else mR->FreshAttempt2Status=S;mR->FreshStatus=S;
  if(!EFI_ERROR(S)){mR->EbsSucceeded=1;break;}
  if(S!=EFI_INVALID_PARAMETER)Finish(S,0x1042+Attempt);
 }
 CHECK(mR->EbsSucceeded==1,17);Phase(S7pEbsExited);
 // All subsequent work is local RAM/direct register reads. In particular the
 // table formerly at mBs is only inspected as bytes and never invoked again.
 mR->RuntimeAfterExit=mH.RuntimeArch->AtRuntime;CHECK(mH.RuntimeArch->AtRuntime==TRUE,18);
 mR->BootTableZero=S7pEbsAllZero(mBs,sizeof(*mBs));CHECK(mR->BootTableZero==1,19);
 mR->SystemCleared=St->BootServices==NULL && St->ConIn==NULL && St->ConsoleInHandle==NULL &&
  St->ConOut==NULL && St->ConsoleOutHandle==NULL && St->StdErr==NULL && St->StandardErrorHandle==NULL;
 CHECK(mR->SystemCleared==1,20);
 REQUIRE(St->RuntimeServices!=NULL && (UINTN)St->RuntimeServices==mR->RuntimeServices,0x1044);
 mR->PostSystemCrc=St->Hdr.CRC32;mR->PostRuntimeCrc=St->RuntimeServices->Hdr.CRC32;
 CHECK(S7pEbsTableValid(&St->Hdr,sizeof(*St),EFI_SYSTEM_TABLE_SIGNATURE) &&
  S7pEbsTableValid(&St->RuntimeServices->Hdr,sizeof(EFI_RUNTIME_SERVICES),EFI_RUNTIME_SERVICES_SIGNATURE),21);
 CountersAfter();mR->PostDaif=Daif();mR->PostVbar=Vbar();
 CHECK(mR->CpuDisableAfter>mR->CpuDisableBefore && (mR->PostDaif&0x80)!=0,22);
 CHECK(mR->TimerSetAfter>=mR->TimerSetBefore+mR->EbsAttempts &&
  mR->TimerStopAfter>=mR->TimerStopBefore+mR->EbsAttempts &&
  mR->TimerStopSuccessAfter>=mR->TimerStopSuccessBefore+mR->EbsAttempts && mR->TimerEffectiveAfter==0,23);
 Irqs=mR->IrqAfter;Ticks=mR->NotifyAfter;Callbacks=mR->TimerCallbacks;Start=Count();mR->QuietStart=Start;
 while(mR->QuietIterations<S7P_EBS_ITERATIONS){
  mR->QuietIterations++;Now=Count();if(Now-Start>=(1ULL<<63))Finish(EFI_DEVICE_ERROR,0x1050);
  if(Now-Start>=mH.Frequency/50)break;
 }
 mR->QuietEnd=Count();mR->QuietValid=(mR->QuietEnd-Start>=mH.Frequency/50 && mR->QuietEnd-Start<(1ULL<<63));
 mR->LateIrq=Shared(mH.IrqEntries)-Irqs;mR->LateNotify=Shared(mH.NotifyCalls)-Ticks;mR->LateCallbacks=mR->TimerCallbacks-Callbacks;
 CHECK(mR->QuietValid && mR->LateIrq==0 && mR->LateNotify==0 && mR->LateCallbacks==0,24);
 CHECK(mR->BeforeExitEvents==mR->EbsAttempts && mR->ExitFailedEvents==mR->EbsAttempts-1 && mR->ExitEvents==1,25);
 REQUIRE(MapGuards() && mR->Flags==S7P_EBS_EVIDENCE_FLAGS_ALL,0x1051);Phase(S7pEbsPost);Finish(EFI_SUCCESS,0);
 return EFI_ABORTED; // Unreachable even if the parent violates its terminal ABI.
}
