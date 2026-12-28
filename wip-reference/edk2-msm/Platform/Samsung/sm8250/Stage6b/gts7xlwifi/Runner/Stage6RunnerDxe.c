/** Resident CPU, real TimerArch and true DXE Core timer-event integration. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage6Common.h"
#include "S7pCpuArch.h"
#include "S7pTimerArch.h"
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/DevicePath.h>
#include <Protocol/Timer.h>
STATIC EFI_GUID mGopFile = {0x3db0addd,0x2a4d,0x4e73,{0xb2,0x15,0x50,0x01,0xc6,0xd3,0x20,0xa9}};
STATIC EFI_GUID mHandoff = {0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b}};
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *mGop;

STATIC EFI_STATUS PrepareGop (EFI_HANDLE Parent, EFI_HANDLE *Controller)
{
  EFI_LOADED_IMAGE_PROTOCOL *Self, *Loaded;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  EFI_DEVICE_PATH_PROTOCOL *ParentPath, *Path;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH Node;
  EFI_HANDLE Image = NULL, Drivers[2], *Handles;
  EFI_GUID *LoadedFile;
  EFI_STATUS Status;
  UINTN Count;
  S6_RECORD *R = S6Record ();
  Status = gBS->HandleProtocol (Parent, &gEfiLoadedImageProtocolGuid, (VOID **)&Self);
  if (EFI_ERROR (Status) || Self == NULL) { return EFI_NOT_FOUND; }
  Status = gBS->HandleProtocol (Self->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR (Status) || Fv == NULL) { return EFI_NOT_FOUND; }
  Status = gBS->HandleProtocol (Self->DeviceHandle, &gEfiDevicePathProtocolGuid, (VOID **)&ParentPath);
  if (EFI_ERROR (Status) || !IsDevicePathValid (ParentPath, 4096)) { return EFI_COMPROMISED_DATA; }
  R->FvHandle = (UINTN)Self->DeviceHandle;
  EfiInitializeFwVolDevicepathNode (&Node, &mGopFile);
  Path = AppendDevicePathNode (ParentPath, (EFI_DEVICE_PATH_PROTOCOL *)&Node);
  if (Path == NULL) { return EFI_OUT_OF_RESOURCES; }
  S6Publish (2, EFI_SUCCESS);
  Status = gBS->LoadImage (FALSE, Parent, Path, NULL, 0, &Image);
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if (Image != NULL) { gBS->UnloadImage (Image); }
    return Status;
  }
  Status = gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status)) {
    if (Loaded == NULL || !IsDevicePathValid (Loaded->FilePath,
      sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH) + END_DEVICE_PATH_LENGTH)) {
      Status = EFI_COMPROMISED_DATA;
    } else {
      LoadedFile = EfiGetNameGuidFromFwVolDevicePathNode (
        (CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Loaded->FilePath);
      if (Loaded->ParentHandle != Parent || Loaded->DeviceHandle != Self->DeviceHandle ||
          LoadedFile == NULL || !CompareGuid (LoadedFile, &mGopFile) ||
          !IsDevicePathEnd (NextDevicePathNode (Loaded->FilePath)) ||
          Loaded->ImageCodeType != EfiBootServicesCode) { Status = EFI_COMPROMISED_DATA; }
    }
  }
  if (EFI_ERROR (Status)) { gBS->UnloadImage (Image); return Status; }
  Status = gBS->StartImage (Image, NULL, NULL);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateHandleBuffer (ByProtocol, &mHandoff, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { return Status; }
  if (Count != 1) { FreePool (Handles); return EFI_COMPROMISED_DATA; }
  *Controller = Handles[0]; FreePool (Handles);
  Status = gBS->HandleProtocol (*Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&mGop);
  if (EFI_ERROR (Status) || mGop == NULL) {
    Drivers[0] = Image; Drivers[1] = NULL;
    // Priority list, not an allow-list: this independent FV has only the GOP binding.
    gBS->ConnectController (*Controller, Drivers, NULL, FALSE);
    mGop = NULL;
    Status = gBS->HandleProtocol (*Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&mGop);
  }
  if (EFI_ERROR (Status)) { return Status; }
  return S6ValidateGop (mGop);
}

STATIC S7P_CPU_RECORD *mCpuRecord=(VOID *)(UINTN)S7P_CPU_ADDRESS;
STATIC S7P_TIMER_RECORD *mTimerRecord=(VOID *)(UINTN)S7P_TIMER_ADDRESS;
STATIC EFI_CPU_ARCH_PROTOCOL *mCpu;
STATIC EFI_TIMER_ARCH_PROTOCOL *mTimer;
STATIC BOOLEAN mResidentInstalled,mPublicationStarted,mTimerInstalled;
STATIC EFI_HANDLE mCpuHandle,mTimerHandle;
STATIC VOID *mCpuRegistration,*mTimerRegistration;
STATIC EFI_EVENT mCpuNotify,mTimerNotify,mRelative,mPeriodic;

// The ISR and its Core event callbacks update these fields asynchronously.
STATIC UINT64 Shared(CONST UINT64 *P){return *(CONST volatile UINT64 *)P;}
STATIC EFI_STATUS ReadControls(VOID)
{
 S6_RECORD *R=S6Record();UINTN I;
 struct {UINT64(EFIAPI *Read)(VOID);UINT64 *Value;} A[]={
 {Stage6ReadCurrentEl,&R->CurrentEl},{Stage6ReadSctlr,&R->Sctlr},
 {Stage6ReadTcr,&R->Tcr},{Stage6ReadTtbr0,&R->Ttbr0},{Stage6ReadMair,&R->Mair}};
 for(I=0;I<ARRAY_SIZE(A);I++){*A[I].Value=A[I].Read();R->ControlValidMask|=1ULL<<I;}
 R->OriginalDaf=Stage6ReadDaif()&~S7P_CPU_IRQ_MASK;R->Frequency=Stage6ReadFrequency();
 return R->ControlValidMask==31&&R->CurrentEl==1&&(R->Sctlr&1)&&R->Ttbr0&&
  Stage6ReadDaif()==0x3C0&&R->Frequency>0&&R->Frequency<=1000000000ULL?EFI_SUCCESS:EFI_UNSUPPORTED;
}
STATIC VOID EFIAPI CpuNotify(EFI_EVENT Event,VOID *Context)
{
 volatile S6_RECORD *R=S6Record();VOID *Found=NULL;(VOID)Event;(VOID)Context;
 if(!mPublicationStarted){return;}R->NotifyCalls++;
 if(!EFI_ERROR(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found))&&Found==mCpu){R->NotifyMatched++;}
}
STATIC VOID EFIAPI TimerNotify(EFI_EVENT Event,VOID *Context)
{
 volatile S6_RECORD *R=S6Record();VOID *Found=NULL;(VOID)Event;(VOID)Context;
 if(!mTimerRecord->PublishArmed){return;}R->TimerNotifyCalls++;
 if(!EFI_ERROR(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found))&&Found==mTimer){R->TimerNotifyMatched++;}
}
STATIC VOID EFIAPI TimerEvent(EFI_EVENT Event,VOID *Context)
{
 volatile S6_RECORD *R=S6Record();EFI_TPL Tpl;BOOLEAN State=FALSE;UINT64 Now;
 (VOID)Context;Now=Stage6ReadCounter();
 Tpl=gBS->RaiseTPL(TPL_HIGH_LEVEL);gBS->RestoreTPL(Tpl);
 if(EFI_ERROR(mCpu->GetInterruptState(mCpu,&State))||!State||Tpl!=TPL_CALLBACK){R->CallbackFailure=1;}
 if(Event==mRelative){R->RelativeCalls++;R->RelativeAt=Now;R->RelativeTpl=Tpl;R->RelativeIrqState=State;}
 else if(Event==mPeriodic){
  R->PeriodicCalls++;if(R->PeriodicFirstAt==0){R->PeriodicFirstAt=Now;}
  R->PeriodicLastAt=Now;R->PeriodicTpl=Tpl;R->PeriodicIrqState=State;
 }else{R->CallbackFailure=2;}
}
STATIC UINT64 FreshGateFlags(VOID)
{
 UINT64 V=0;UINT32 Enable,Active,Dist;
 Enable=*(CONST volatile UINT32 *)(UINTN)0x17A70100;
 Active=*(CONST volatile UINT32 *)(UINTN)0x17A70300;
 Dist=*(CONST volatile UINT32 *)(UINTN)0x17A00000;
 if((Stage6ReadTimerCtl()&3)==2){V|=1;}
 if(Enable==0){V|=2;}if(Active==0){V|=4;}
 if(Stage6ReadIgrpen()==0){V|=8;}if((Dist&3)==0){V|=16;}return V;
}
STATIC VOID Show(BOOLEAN Passed)
{
 S6_RECORD *R=S6Record();S7P_TIMER_RECORD *T=mTimerRecord;EFI_STATUS S;
 S=S6Text(0,Passed?"TIMER ARCH AND REAL CORE EVENTS PASS":"TIMER ARCH FAILED - SEE DETAILS",Passed?64:255,Passed?255:80,Passed?96:64);
 if(!EFI_ERROR(S)){S=S6Pair(1,"TIMER STATE",(UINT32)T->State,"FAIL",(UINT32)T->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(2,"CPU PUBLISH",(UINT32)R->CpuPublished,"TIMER PUB",(UINT32)R->TimerPublished);}
 if(!EFI_ERROR(S)){S=S6Pair(3,"CORE SLOT",(UINT32)T->RegisterSuccess,"CHECK FAIL",(UINT32)R->FailedCheck);}
 if(!EFI_ERROR(S)){S=S6Pair(4,"IRQ",(UINT32)T->IrqEntries,"OWNED",(UINT32)T->OwnedCount);}
 if(!EFI_ERROR(S)){S=S6Pair(5,"IAR",(UINT32)T->IarReads,"EOI",(UINT32)T->EoiWrites);}
 if(!EFI_ERROR(S)){S=S6Pair(6,"DIR",(UINT32)T->DirWrites,"NOTIFY",(UINT32)T->NotifyCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(7,"RELATIVE",(UINT32)R->RelativeCalls,"PERIODIC",(UINT32)R->PeriodicCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(8,"REL TPL",(UINT32)R->RelativeTpl,"PER TPL",(UINT32)R->PeriodicTpl);}
 if(!EFI_ERROR(S)){S=S6Pair(9,"REL IRQ ON",(UINT32)R->RelativeIrqState,"PER IRQ ON",(UINT32)R->PeriodicIrqState);}
 if(!EFI_ERROR(S)){S=S6Pair(10,"HIGH IRQ",(UINT32)(R->HighIrqAfter-R->HighIrqBefore),"DEFERRED",(UINT32)(R->DeferredIrq-R->HighIrqBefore));}
 if(!EFI_ERROR(S)){S=S6Pair(11,"ASYNC FP",(UINT32)R->AsyncPassed,"CALL FAIL",(UINT32)R->CallbackFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(12,"STOP PERIOD",(UINT32)R->StopPeriod,"QUIET",(UINT32)R->TimerTerminal);}
 if(!EFI_ERROR(S)){S=S6Pair(13,"LATE IRQ",(UINT32)(R->ObserveIrq-R->StopIrq),"LATE TICK",(UINT32)(R->ObserveNotify-R->StopNotify));}
 if(!EFI_ERROR(S)){S=S6Pair(14,"GATES",(UINT32)R->ControllerGateFlags,"TERM STOP",(UINT32)R->TerminalStopped);}
 if(!EFI_ERROR(S)){S=S6Pair(15,"CPU FLAGS",(UINT32)mCpuRecord->Flags,"TMR FLAGS",(UINT32)T->Flags);}
 if(!EFI_ERROR(S)){S=S6Pair(16,"FINAL DAIF",(UINT32)R->DaifFinal,"NESTED",(UINT32)mCpuRecord->NestedEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(17,"STAGE",(UINT32)R->Stage,"CPU FAIL",(UINT32)mCpuRecord->FirstFailure);}
 if(!EFI_ERROR(S)){S=R->VbarFinal?S6Hex(18,"RESIDENT VBAR",R->VbarFinal):S6Text(18,"RESIDENT VBAR UNREAD",255,220,80);}
 if(!EFI_ERROR(S)){S=S6Text(19,"UEFI TIMER SERVICES - NO WINDOWS YET",80,220,255);}R->DisplayStatus=S;
}
STATIC VOID EFIAPI CpuFatal(CONST S7P_CPU_RECORD *C)
{
 S6_RECORD *R=S6Record();R->Reason=C->FirstFailure;R->FailedCheck=0xF0;
 R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();S6Publish(255,EFI_DEVICE_ERROR);Show(FALSE);
}
STATIC VOID EFIAPI TimerFatal(CONST S7P_TIMER_RECORD *T)
{
 S6_RECORD *R=S6Record();R->Reason=T->FirstFailure;R->FailedCheck=0xF1;
 R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();S6Publish(255,EFI_DEVICE_ERROR);Show(FALSE);
}
STATIC NORETURN VOID Stop(EFI_STATUS Status,UINT64 Check)
{
 S6_RECORD *R=S6Record();BOOLEAN Safe=TRUE;
 if(EFI_ERROR(Status)){R->FailedCheck=Check;}
 if(mTimerInstalled){R->TimerTerminal=S7pTimerTerminalStop(EFI_ERROR(Status)?Check:0);Safe=R->TimerTerminal==1;}
 if(mPublicationStarted||mCpuRecord->PublishArmed){
  R->TerminalStopped=S7pCpuTerminalStop(EFI_ERROR(Status)?Check:0);Safe=Safe&&R->TerminalStopped==1;
  R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();
 }else if(mResidentInstalled||mCpuRecord->Magic==S7P_CPU_MAGIC){
  if(EFI_ERROR(S7pCpuRollbackBeforePublication())){Safe=FALSE;}
  R->RollbackOutcome=((CONST S7P_TIMER_HANDOFF *)(UINTN)S7P_HANDOFF_ADDRESS)->Outcome;
 }else if(R->PrepOutcome==S7pHandoffSourceVerified){R->RollbackOutcome=S7pCpuPrepareRollback();}
 if(!Safe){Status=EFI_DEVICE_ERROR;R->FailedCheck=0xF2;}
 if(!EFI_ERROR(Status)&&(!S7pCpuCheckResident()||!S7pTimerCheckStopped()||
  R->DaifFinal!=0x3C0||R->VbarFinal!=mCpuRecord->ResidentVbar||mCpuRecord->FirstFailure||
  mTimerRecord->FirstFailure||mTimerRecord->DirWrites||!R->TimerTerminal)){
  Status=EFI_COMPROMISED_DATA;R->FailedCheck=60;
 }
 S6Publish(EFI_ERROR(Status)?255:100,Status);Show(!EFI_ERROR(Status));CpuDeadLoop();UNREACHABLE();
}
#define REQUIRE(Condition,Id) do{if(!(Condition)){Stop(EFI_COMPROMISED_DATA,Id);}S6Record()->PassedChecks|=1ULL<<((Id)-1);}while(0)
// Independent counter/iteration/stagnation limits; no WaitForEvent or Stall.
STATIC BOOLEAN WaitCounts(UINT64 IrqTarget,UINT64 RelativeTarget,UINT64 PeriodicTarget,UINT64 Ticks)
{
 UINT64 Start=Stage6ReadCounter(),Previous=Start,Now,N,Stale=0;S6_RECORD *R=S6Record();
 for(N=0;N<0x1000000;N++){
  Now=Stage6ReadCounter();if(((Now-Start)|(Now-Previous))>>63){return FALSE;}if(Now-Start>=Ticks){return FALSE;}
  if(Now==Previous){if(++Stale>=0x100000){return FALSE;}}else{Stale=0;}Previous=Now;
  if(Shared(&mTimerRecord->IrqEntries)>=IrqTarget&&Shared(&R->RelativeCalls)>=RelativeTarget&&
   Shared(&R->PeriodicCalls)>=PeriodicTarget){return TRUE;}
 }return FALSE;
}
STATIC BOOLEAN ObserveTicks(UINT64 Ticks)
{
 UINT64 Start=Stage6ReadCounter(),Previous=Start,Now,N,Stale=0;
 for(N=0;N<0x1000000;N++){
  Now=Stage6ReadCounter();if(((Now-Start)|(Now-Previous))>>63){return FALSE;}if(Now-Start>=Ticks){return TRUE;}
  if(Now==Previous){if(++Stale>=0x100000){return FALSE;}}else{Stale=0;}Previous=Now;
 }return FALSE;
}
EFI_STATUS EFIAPI Stage6RunnerEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *SystemTable)
{
 S6_RECORD *R=S6Record();S7P_CPU_RECORD *C=mCpuRecord;S7P_TIMER_RECORD *T=mTimerRecord;
 S7P_IRQ_EVIDENCE *E=(VOID *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
 EFI_HANDLE Controller;EFI_STATUS Status;VOID *Found=NULL;EFI_TPL Previous;UINT64 Period,Before,Clobber,Frames;BOOLEAN IrqState=FALSE;
 (VOID)SystemTable;ZeroMem(R,sizeof(*R));ZeroMem(C,sizeof(*C));ZeroMem(T,sizeof(*T));
 R->Version=1;R->Size=sizeof(*R);R->RunnerHandle=(UINTN)ImageHandle;R->CoreRaiseTplAddress=(UINTN)gBS->RaiseTPL;
 R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
 R->CpuAddress=S7P_CPU_ADDRESS;R->CpuSize=sizeof(*C);R->PrepAddress=S7P_IRQ_EVIDENCE_ADDRESS;
 R->PrepOutcome=MAX_UINT64;R->TimerAddress=S7P_TIMER_ADDRESS;R->TimerSize=sizeof(*T);
 S6Publish(1,EFI_SUCCESS);Status=PrepareGop(ImageHandle,&Controller);
 if(EFI_ERROR(Status)){S6Publish(255,Status);CpuDeadLoop();}
 Status=S6ValidateGop(mGop);if(EFI_ERROR(Status)){S6Publish(255,Status);CpuDeadLoop();}
 S6Clear();S6Text(0,"PREPARING REAL TIMER SERVICES",255,220,80);
 Status=ReadControls();if(EFI_ERROR(Status)){Stop(Status,1);}S6Publish(15,EFI_SUCCESS);
 REQUIRE(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,1);
 REQUIRE(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,2);R->TimerAbsent=1;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,CpuNotify,NULL,&mCpuNotify)),3);R->NotifyCreated=1;
 REQUIRE(!EFI_ERROR(gBS->RegisterProtocolNotify(&gEfiCpuArchProtocolGuid,mCpuNotify,&mCpuRegistration)),4);R->NotifyRegistered=1;
 S6Publish(20,EFI_NOT_READY);R->PrepOutcome=S7pCpuPrepare(E);REQUIRE(R->PrepOutcome==S7pHandoffSourceVerified,5);
 Status=S7pCpuInstallResident(C,CpuFatal);R->CpuInstallStatus=Status;REQUIRE(!EFI_ERROR(Status),6);mResidentInstalled=TRUE;
 mCpu=S7pCpuGetProtocol();REQUIRE(mCpu!=NULL,7);S6Publish(30,EFI_SUCCESS);
 R->ContextProbePassed=S7pCpuRunContextProbe();REQUIRE(R->ContextProbePassed==1&&S7pCpuCheckResident(),8);
 Status=S7pCpuBeginPublication();R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),9);
 mPublicationStarted=TRUE;S6Publish(40,EFI_NOT_READY);
 Status=gBS->InstallMultipleProtocolInterfaces(&mCpuHandle,&gEfiCpuArchProtocolGuid,mCpu,NULL);
 R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),10);R->CpuPublished=1;
 REQUIRE(!EFI_ERROR(S7pCpuObservePublication()),11);R->PublicationObserved=1;
 REQUIRE(R->NotifyCalls==1&&R->NotifyMatched==1&&C->EnableCalls>0,12);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found))&&Found==mCpu&&
  !EFI_ERROR(mCpu->GetInterruptState(mCpu,&IrqState))&&IrqState,50);R->CpuFound=1;R->InitialIrqState=IrqState;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,TimerNotify,NULL,&mTimerNotify)),13);R->TimerNotifyCreated=1;
 REQUIRE(!EFI_ERROR(gBS->RegisterProtocolNotify(&gEfiTimerArchProtocolGuid,mTimerNotify,&mTimerRegistration)),14);R->TimerNotifyRegistered=1;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,TimerEvent,NULL,&mRelative)),15);R->RelativeCreated=1;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,TimerEvent,NULL,&mPeriodic)),16);R->PeriodicCreated=1;
 S6Publish(50,EFI_NOT_READY);Status=S7pTimerInstallResident(T,mCpu,gBS,TimerFatal);R->TimerInstallStatus=Status;
 // Even an install failure can leave a resident handler. Do not unload this image.
 mTimerInstalled=T->Magic==S7P_TIMER_MAGIC;REQUIRE(!EFI_ERROR(Status)&&mTimerInstalled,17);
 mTimer=S7pTimerGetProtocol();REQUIRE(mTimer!=NULL,18);
 REQUIRE(!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period==0&&T->IrqEntries==0&&T->NotifyCalls==0,19);
 REQUIRE(!EFI_ERROR(S7pTimerBeginPublication()),20);S6Publish(60,EFI_NOT_READY);
 Status=gBS->InstallMultipleProtocolInterfaces(&mTimerHandle,&gEfiTimerArchProtocolGuid,mTimer,NULL);
 R->TimerPublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),21);R->TimerPublished=1;
 REQUIRE(!EFI_ERROR(S7pTimerObservePublication()),22);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found))&&Found==mTimer,23);R->TimerFound=1;
 R->TimerRegistered=T->RegisterSuccess;
 REQUIRE(R->TimerNotifyCalls==1&&R->TimerNotifyMatched==1&&T->RegisterSuccess==1&&T->NotifyPointer!=0&&T->RegisterCalls==1,24);
 REQUIRE(!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period==0&&T->IrqEntries==0&&T->NotifyCalls==0,25);
 R->RelativeDue=250000;R->PeriodicDue=100000;R->BeginCounter=Stage6ReadCounter();
 REQUIRE(!EFI_ERROR(gBS->SetTimer(mRelative,TimerRelative,R->RelativeDue)),26);R->RelativeScheduled=1;
 REQUIRE(!EFI_ERROR(gBS->SetTimer(mPeriodic,TimerPeriodic,R->PeriodicDue)),27);R->PeriodicScheduled=1;
 R->RequestedPeriod=100000;Status=mTimer->SetTimerPeriod(mTimer,R->RequestedPeriod);R->PeriodSetStatus=Status;
 REQUIRE(!EFI_ERROR(Status),28);REQUIRE(!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period>=R->RequestedPeriod,29);R->ActualPeriod=Period;R->RunPeriodTicks=T->PeriodTicks;
 S6Publish(70,EFI_NOT_READY);Clobber=C->AsyncClobberCount;R->AsyncInitial=Clobber;R->AsyncEntryIrq=Shared(&T->IrqEntries);Frames=C->AsyncPatternFrames;
 R->AsyncDeadline=Stage6ReadCounter()+R->Frequency/10;
 R->AsyncPassed=Stage6AsyncProbe(&C->AsyncClobberCount,R->AsyncInitial,R->AsyncDeadline,0x1000000,2);
 R->AsyncFinal=Shared(&C->AsyncClobberCount);R->AsyncExitIrq=Shared(&T->IrqEntries);
 REQUIRE(R->AsyncPassed==1&&R->AsyncFinal-R->AsyncInitial>=2&&C->AsyncClobberCount-Clobber>=2&&
  C->AsyncPatternFrames-Frames>=2&&C->AsyncProbeFailures==0&&C->AsyncProbeArmed==0&&(Stage6ReadDaif()&0x80),30);
 REQUIRE(!EFI_ERROR(mCpu->EnableInterrupt(mCpu)),31);
 REQUIRE(WaitCounts(3,1,3,R->Frequency/10),32);
 REQUIRE(Shared(&R->RelativeCalls)==1&&Shared(&R->CallbackFailure)==0&&R->RelativeTpl==TPL_CALLBACK&&R->PeriodicTpl==TPL_CALLBACK&&
  R->RelativeIrqState==1&&R->PeriodicIrqState==1&&R->RelativeAt-R->BeginCounter>=R->Frequency/40,33);
 S6Publish(75,EFI_SUCCESS);Previous=gBS->RaiseTPL(TPL_HIGH_LEVEL);
 R->HighBegin=Stage6ReadCounter();R->HighDaif=Stage6ReadDaif();R->HighIrqBefore=Shared(&T->IrqEntries);R->HighNotifyBefore=Shared(&T->NotifyCalls);
 R->HighRelativeBefore=Shared(&R->RelativeCalls);R->HighPeriodicBefore=Shared(&R->PeriodicCalls);
 Status=ObserveTicks(R->Frequency/30+1)?EFI_SUCCESS:EFI_TIMEOUT;
 R->HighEnd=Stage6ReadCounter();R->HighIrqAfter=Shared(&T->IrqEntries);R->HighNotifyAfter=Shared(&T->NotifyCalls);
 R->HighRelativeAfter=Shared(&R->RelativeCalls);R->HighPeriodicAfter=Shared(&R->PeriodicCalls);
 // On error, do not RestoreTPL into an unverified state.
 REQUIRE(!EFI_ERROR(Status)&&(R->HighDaif&0x3C0)==0x3C0&&R->HighIrqAfter==R->HighIrqBefore&&R->HighNotifyAfter==R->HighNotifyBefore&&R->HighRelativeAfter==R->HighRelativeBefore&&R->HighPeriodicAfter==R->HighPeriodicBefore,34);
 gBS->RestoreTPL(Previous);R->RestoredDaif=Stage6ReadDaif();
 REQUIRE(WaitCounts(R->HighIrqBefore+1,1,3,R->Frequency/10),35);
 R->DeferredIrq=Shared(&T->IrqEntries);R->DeferredNotify=Shared(&T->NotifyCalls);
 REQUIRE(R->DeferredNotify>R->HighNotifyBefore&&(R->RestoredDaif&0x80)==0,36);
 Before=Shared(&T->IrqEntries);REQUIRE(WaitCounts(Before+3,1,4,R->Frequency/10),37);
 REQUIRE(Shared(&R->CallbackFailure)==0&&Shared(&R->RelativeCalls)==1,38);
 S6Publish(80,EFI_SUCCESS);Status=mTimer->SetTimerPeriod(mTimer,0);R->StopStatus=Status;REQUIRE(!EFI_ERROR(Status),41);
 REQUIRE(!EFI_ERROR(mTimer->SetTimerPeriod(mTimer,0))&&!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period==0&&S7pTimerCheckStopped(),42);R->StopPeriod=Period;
 R->StopIrq=Shared(&T->IrqEntries);R->StopNotify=Shared(&T->NotifyCalls);R->StopRelative=Shared(&R->RelativeCalls);R->StopPeriodic=Shared(&R->PeriodicCalls);
 R->StopDaif=Stage6ReadDaif();REQUIRE(R->StopDaif==0x340,48);
 R->ObserveBegin=Stage6ReadCounter();REQUIRE(R->RunPeriodTicks>0&&R->RunPeriodTicks<=R->Frequency/10&&ObserveTicks(2*R->RunPeriodTicks),43);R->ObserveEnd=Stage6ReadCounter();
 R->ObserveIrq=Shared(&T->IrqEntries);R->ObserveNotify=Shared(&T->NotifyCalls);R->ObserveRelative=Shared(&R->RelativeCalls);R->ObservePeriodic=Shared(&R->PeriodicCalls);R->ObserveDaif=Stage6ReadDaif();REQUIRE(R->ObserveDaif==0x340,49);
 REQUIRE(R->ObserveIrq==R->StopIrq&&R->ObserveNotify==R->StopNotify&&R->ObserveRelative==R->StopRelative&&R->ObservePeriodic==R->StopPeriodic,44);
 REQUIRE(!EFI_ERROR(gBS->SetTimer(mRelative,TimerCancel,0))&&!EFI_ERROR(gBS->SetTimer(mPeriodic,TimerCancel,0)),39);
 REQUIRE(!EFI_ERROR(gBS->CloseEvent(mRelative))&&!EFI_ERROR(gBS->CloseEvent(mPeriodic)),40);
 R->ControllerGateFlags=FreshGateFlags();R->EndCounter=Stage6ReadCounter();
 REQUIRE(R->ControllerGateFlags==31&&S7pCpuCheckResident()&&S7pTimerCheckStopped()&&R->EndCounter-R->BeginCounter<R->Frequency/2,45);
 R->TimerIrq=T->IrqEntries;R->TimerOwned=T->OwnedCount;R->TimerIar=T->IarReads;R->TimerEoi=T->EoiWrites;
 R->TimerDir=T->DirWrites;R->TimerNotify=T->NotifyCalls;R->TimerRemainder=T->NotifyRemainder;R->TimerGeneration=T->Generation;
 REQUIRE(T->IrqEntries>=7&&T->IrqEntries==T->OwnedCount&&T->OwnedCount==T->IarReads&&T->IarReads==T->EoiWrites&&
  T->EoiWrites==T->NotifyCalls&&T->IrqEntries<=S7P_TIMER_LOG_COUNT&&T->DirWrites==0&&T->FirstFailure==0&&T->UnexpectedCount==0&&T->SpuriousCount==0&&
  Shared(&R->CallbackFailure)==0&&Shared(&R->RelativeCalls)==1&&Shared(&R->PeriodicCalls)>=4,46);
 REQUIRE(C->IrqEntries==T->IrqEntries&&C->NestedEntries==0&&C->UnexpectedEntries==0&&C->FiqEntries==0&&C->SerrorEntries==0&&C->FirstFailure==0,47);
 S6Publish(90,EFI_SUCCESS);Stop(EFI_SUCCESS,0);return EFI_ABORTED;
}


