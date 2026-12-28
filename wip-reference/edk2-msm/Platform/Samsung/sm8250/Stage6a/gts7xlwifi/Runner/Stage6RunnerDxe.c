/** CPU-only resident publication and real DXE Core TPL/event integration. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage6Common.h"
#include "S7pCpuArch.h"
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


STATIC S7P_CPU_RECORD *mCpuRecord=(S7P_CPU_RECORD *)(UINTN)S7P_CPU_ADDRESS;
STATIC EFI_CPU_ARCH_PROTOCOL *mCpu;
STATIC BOOLEAN mResidentInstalled,mPublicationStarted;
STATIC EFI_HANDLE mCpuHandle;
STATIC VOID *mRegistration;
STATIC EFI_EVENT mNotify,mRegular;

STATIC EFI_STATUS ReadControls(VOID)
{
 S6_RECORD *R=S6Record();UINTN I;
 struct {UINT64(EFIAPI *Read)(VOID);UINT64 *Value;} A[]={
 {Stage6ReadCurrentEl,&R->CurrentEl},{Stage6ReadSctlr,&R->Sctlr},
 {Stage6ReadTcr,&R->Tcr},{Stage6ReadTtbr0,&R->Ttbr0},{Stage6ReadMair,&R->Mair}};
 for(I=0;I<ARRAY_SIZE(A);I++){*A[I].Value=A[I].Read();R->ControlValidMask|=1ULL<<I;}
 R->OriginalDaf=Stage6ReadDaif()&~S7P_CPU_IRQ_MASK;
 R->Frequency=Stage6ReadFrequency();
 return R->ControlValidMask==0x1F&&R->CurrentEl==1&&(R->Sctlr&1)&&R->Ttbr0&&
  Stage6ReadDaif()==0x3C0&&R->Frequency>0&&R->Frequency<=1000000000ULL?EFI_SUCCESS:EFI_UNSUPPORTED;
}
STATIC VOID EFIAPI CpuNotify(EFI_EVENT Event,VOID *Context)
{
 S6_RECORD *R=S6Record();VOID *Found=NULL;BOOLEAN State=FALSE;
 (VOID)Event;(VOID)Context;
 if(!mPublicationStarted){return;}
 R->NotifyCalls++;
 if(!EFI_ERROR(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found))&&Found==mCpu){R->NotifyMatched++;}
 if(mCpu!=NULL&&!EFI_ERROR(mCpu->GetInterruptState(mCpu,&State))){R->InitialIrqState=State;}
}
STATIC VOID EFIAPI RegularNotify(EFI_EVENT Event,VOID *Context)
{
 S6_RECORD *R=S6Record();EFI_TPL Tpl;BOOLEAN State=FALSE;
 (VOID)Event;(VOID)Context;R->CallbackCalls++;
 Tpl=gBS->RaiseTPL(TPL_HIGH_LEVEL);R->CallbackTpl=Tpl;gBS->RestoreTPL(Tpl);
 if(mCpu!=NULL&&!EFI_ERROR(mCpu->GetInterruptState(mCpu,&State))){R->CallbackIrqState=State;}
}
STATIC UINT64 FreshGateFlags(VOID)
{
 UINT64 V=0;UINT32 Enable,Active,Dist;
 Enable=*(CONST volatile UINT32 *)(UINTN)0x17A70100;
 Active=*(CONST volatile UINT32 *)(UINTN)0x17A70300;
 Dist=*(CONST volatile UINT32 *)(UINTN)0x17A00000;
 if((Stage6ReadTimerCtl()&3)==2){V|=1;}
 if(Enable==0){V|=2;}if(Active==0){V|=4;}
 if(Stage6ReadIgrpen()==0){V|=8;}if((Dist&3)==0){V|=16;}
 return V;
}
STATIC VOID Show(BOOLEAN Passed)
{
 S6_RECORD *R=S6Record();S7P_CPU_RECORD *C=mCpuRecord;EFI_STATUS S;
 S=S6Text(0,Passed?"CPU ARCH AND CORE TPL EVENT PASS":"CPU PUBLICATION FAILED - SEE DETAILS",Passed?64:255,Passed?255:80,Passed?96:64);
 if(!EFI_ERROR(S)){S=S6Pair(1,"CPU STATE",(UINT32)C->State,"FAIL",(UINT32)C->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(2,"PREPARE",(UINT32)R->PrepOutcome,"PUBLISHED",(UINT32)R->CpuPublished);}
 if(!EFI_ERROR(S)){S=S6Pair(3,"CONTEXT",(UINT32)R->ContextProbePassed,"CHECK FAIL",(UINT32)R->FailedCheck);}
 if(!EFI_ERROR(S)){S=S6Pair(4,"NOTIFY",(UINT32)R->NotifyCalls,"MATCH",(UINT32)R->NotifyMatched);}
 if(!EFI_ERROR(S)){S=S6Pair(5,"SIGNAL",(UINT32)R->SignalCalls,"CALLBACK",(UINT32)R->CallbackCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(6,"CALLBACK TPL",(UINT32)R->CallbackTpl,"IRQ ON",(UINT32)R->CallbackIrqState);}
 if(!EFI_ERROR(S)){S=S6Pair(7,"HIGH DAIF",(UINT32)R->HighDaif,"AFTER",(UINT32)R->RestoredDaif);}
 if(!EFI_ERROR(S)){S=S6Pair(8,"ENABLE",(UINT32)C->EnableCalls,"DISABLE",(UINT32)C->DisableCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(9,"SYNC",(UINT32)C->SyncEntries,"IRQ",(UINT32)C->IrqEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(10,"FIQ",(UINT32)C->FiqEntries,"SERROR",(UINT32)C->SerrorEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(11,"MEM CALLS",(UINT32)C->MemoryCalls,"TIMER AP",(UINT32)!R->TimerAbsent);}
 if(!EFI_ERROR(S)){S=S6Pair(12,"STOPPED",(UINT32)R->SourceStopped,"GATES",(UINT32)R->GateFlags);}
 if(!EFI_ERROR(S)){S=R->VbarFinal?S6Hex(13,"VBAR",R->VbarFinal):S6Text(13,"VBAR UNREAD",255,220,80);}
 if(!EFI_ERROR(S)){S=S6Pair(14,"STACK",(UINT32)C->StackReadback,"CANARY",(UINT32)C->StackCanaryVerified);}
 if(!EFI_ERROR(S)){S=S6Pair(15,"UNEXPECTED",(UINT32)C->UnexpectedEntries,"NESTED",(UINT32)C->NestedEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(16,"FINAL DAIF",(UINT32)R->DaifFinal,"TERM STOP",(UINT32)R->TerminalStopped);}
 if(!EFI_ERROR(S)){S=S6Pair(17,"FLAGS",(UINT32)C->Flags,"ROLLBACK",(UINT32)R->RollbackOutcome);}
 if(!EFI_ERROR(S)){S=S6Pair(18,"STAGE",(UINT32)R->Stage,"FATAL",(UINT32)C->FatalCode);}
 if(!EFI_ERROR(S)){S=S6Text(19,"CPU ONLY - NO TIMER AP OR WINDOWS",80,220,255);}
 R->DisplayStatus=S;
}
STATIC VOID EFIAPI FatalSink(CONST S7P_CPU_RECORD *C)
{
 S6_RECORD *R=S6Record();R->Reason=C->FirstFailure;R->FailedCheck=0xF0;
 R->TerminalStopped=(C->Flags&S7P_CPU_F_TERMINAL_SOURCE_STOPPED)!=0;
 R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();S6Publish(255,EFI_DEVICE_ERROR);Show(FALSE);
}
STATIC NORETURN VOID Stop(EFI_STATUS Status,UINT64 Check)
{
 S6_RECORD *R=S6Record();BOOLEAN Safe=TRUE;
 if(EFI_ERROR(Status)){R->FailedCheck=Check;}
 if(mPublicationStarted||mCpuRecord->PublishArmed){
  R->TerminalStopped=S7pCpuTerminalStop(EFI_ERROR(Status)?Check:0);
  Safe=R->TerminalStopped==1;
 }else if(mResidentInstalled||mCpuRecord->Magic==S7P_CPU_MAGIC){
  Status=EFI_ERROR(S7pCpuRollbackBeforePublication())?EFI_DEVICE_ERROR:Status;
  R->RollbackOutcome=((CONST S7P_TIMER_HANDOFF *)(UINTN)S7P_HANDOFF_ADDRESS)->Outcome;
 }else if(R->PrepOutcome==S7pHandoffSourceVerified){R->RollbackOutcome=S7pCpuPrepareRollback();}
 if(mPublicationStarted||mCpuRecord->PublishArmed){
  R->SourceStopped=R->TerminalStopped;R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();
 }else{
  CONST S7P_IRQ_EVIDENCE *P=(CONST VOID *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
  R->SourceStopped=0;R->VbarFinal=P->Magic==S7P_IRQ_MAGIC?P->FinalVbar:0;R->DaifFinal=P->Magic==S7P_IRQ_MAGIC?P->FinalDaif:0;
 }
 if(!Safe){Status=EFI_DEVICE_ERROR;R->FailedCheck=0xF1;}
 if(!EFI_ERROR(Status)){
  if(mCpuRecord->Magic!=S7P_CPU_MAGIC||mCpuRecord->Version!=1||mCpuRecord->Size!=sizeof(*mCpuRecord)||
   mCpuRecord->State!=S7pCpuTerminal||mCpuRecord->Flags!=0x7F||mCpuRecord->FirstFailure!=0||mCpuRecord->FatalCode!=0||
   R->TerminalStopped!=1||R->VbarFinal!=mCpuRecord->ResidentVbar||R->DaifFinal!=0x3C0||!S7pCpuCheckResident()){
   Status=EFI_COMPROMISED_DATA;R->FailedCheck=27;
  }else{R->PassedChecks|=1ULL<<26;}
 }
 S6Publish(EFI_ERROR(Status)?255:100,Status);Show(!EFI_ERROR(Status));CpuDeadLoop();UNREACHABLE();
}
#define REQUIRE(Condition,Id) do{if(!(Condition)){Stop(EFI_COMPROMISED_DATA,Id);}S6Record()->PassedChecks|=1ULL<<((Id)-1);}while(0)

EFI_STATUS EFIAPI Stage6RunnerEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *SystemTable)
{
 S6_RECORD *R=S6Record();S7P_CPU_RECORD *C=mCpuRecord;S7P_IRQ_EVIDENCE *E=(VOID *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
 EFI_HANDLE Controller;EFI_STATUS Status;VOID *Found=NULL;BOOLEAN State=FALSE;EFI_TPL Previous;UINT64 Start,Now,N;
 (VOID)SystemTable;ZeroMem(R,sizeof(*R));ZeroMem(C,sizeof(*C));R->Version=1;R->Size=sizeof(*R);
 R->RunnerHandle=(UINTN)ImageHandle;R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
 R->CpuAddress=S7P_CPU_ADDRESS;R->CpuSize=sizeof(*C);R->PrepAddress=S7P_IRQ_EVIDENCE_ADDRESS;R->PrepOutcome=MAX_UINT64;
 S6Publish(1,EFI_SUCCESS);Status=PrepareGop(ImageHandle,&Controller);if(EFI_ERROR(Status)){S6Publish(255,Status);CpuDeadLoop();}
 Status=S6ValidateGop(mGop);if(EFI_ERROR(Status)){S6Publish(255,Status);CpuDeadLoop();}S6Clear();S6Text(0,"PREPARING RESIDENT CPU SERVICES",255,220,80);
 Status=ReadControls();if(EFI_ERROR(Status)){Stop(Status,1);}S6Publish(15,EFI_SUCCESS);
 REQUIRE(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,1);
 REQUIRE(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,2);R->TimerAbsent=1;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,CpuNotify,NULL,&mNotify)),3);R->NotifyCreated=1;
 REQUIRE(!EFI_ERROR(gBS->RegisterProtocolNotify(&gEfiCpuArchProtocolGuid,mNotify,&mRegistration)),4);R->NotifyRegistered=1;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,RegularNotify,NULL,&mRegular)),5);R->EventCreated=1;
 S6Publish(20,EFI_NOT_READY);R->PrepOutcome=S7pCpuPrepare(E);REQUIRE(R->PrepOutcome==S7pHandoffSourceVerified,6);
 Status=S7pCpuInstallResident(C,FatalSink);R->CpuInstallStatus=Status;REQUIRE(!EFI_ERROR(Status),7);mResidentInstalled=TRUE;
 mCpu=S7pCpuGetProtocol();REQUIRE(mCpu!=NULL,8);S6Publish(50,EFI_SUCCESS);
 R->ContextProbePassed=S7pCpuRunContextProbe();REQUIRE(R->ContextProbePassed==1&&S7pCpuCheckResident(),9);
 S6Publish(60,EFI_SUCCESS);Status=S7pCpuBeginPublication();R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),10);
 mPublicationStarted=TRUE;S6Publish(70,EFI_NOT_READY);
 Status=gBS->InstallMultipleProtocolInterfaces(&mCpuHandle,&gEfiCpuArchProtocolGuid,mCpu,NULL);
 R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),11);R->CpuPublished=1;
 REQUIRE(!EFI_ERROR(S7pCpuObservePublication()),12);R->PublicationObserved=1;
 R->EnableCallsAtPublish=C->EnableCalls;R->DisableCallsAtPublish=C->DisableCalls;
 REQUIRE(R->NotifyCalls==1&&R->NotifyMatched==1&&C->EnableCalls>0,13);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found))&&Found==mCpu,14);R->CpuFound=1;
 REQUIRE(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,15);
 REQUIRE(!EFI_ERROR(mCpu->GetInterruptState(mCpu,&State))&&State,16);R->InitialIrqState=State;
 R->BeginCounter=Stage6ReadCounter();Previous=gBS->RaiseTPL(TPL_HIGH_LEVEL);
 R->HighDaif=Stage6ReadDaif();State=TRUE;Status=mCpu->GetInterruptState(mCpu,&State);R->HighIrqState=State;
 // Bounded hold at HIGH. No enabled hardware source or TimerArch exists.
 Start=Stage6ReadCounter();for(N=0;N<1048576;N++){Now=Stage6ReadCounter();if(Now-Start>=R->Frequency/10000+1){break;}}
 gBS->RestoreTPL(Previous);R->RestoredDaif=Stage6ReadDaif();
 REQUIRE(!EFI_ERROR(Status)&&R->HighIrqState==0&&(R->HighDaif&0x3C0)==0x3C0&&N<1048576,17);
 State=FALSE;REQUIRE(!EFI_ERROR(mCpu->GetInterruptState(mCpu,&State))&&State,18);R->RestoredIrqState=State;
 REQUIRE((R->RestoredDaif&~S7P_CPU_IRQ_MASK)==R->OriginalDaf&&(R->RestoredDaif&S7P_CPU_IRQ_MASK)==0,19);
 S6Publish(80,EFI_SUCCESS);R->SignalCalls++;REQUIRE(!EFI_ERROR(gBS->SignalEvent(mRegular)),20);
 REQUIRE(R->CallbackCalls==1&&R->CallbackTpl==TPL_CALLBACK&&R->CallbackIrqState==1,21);
 R->EndCounter=Stage6ReadCounter();REQUIRE(R->EndCounter-R->BeginCounter<R->Frequency/5,22);
 R->EnableCallsFinal=C->EnableCalls;R->DisableCallsFinal=C->DisableCalls;
 REQUIRE(R->EnableCallsFinal>R->EnableCallsAtPublish&&R->DisableCallsFinal>R->DisableCallsAtPublish,23);
 R->GateFlags=FreshGateFlags();R->SourceStopped=R->GateFlags&1;
 REQUIRE(R->GateFlags==31&&S7pCpuCheckResident(),24);
 REQUIRE(C->ContextProbeCalls==1&&C->ContextProbePassed==1&&C->SyncEntries==1&&C->IrqEntries==0&&
 C->FiqEntries==0&&C->SerrorEntries==0&&C->UnexpectedEntries==0&&C->NestedEntries==0&&C->HandlerCalls==1,25);
 REQUIRE(C->Magic==S7P_CPU_MAGIC&&C->Version==1&&C->Size==sizeof(*C)&&C->State==S7pCpuPublished&&
 C->PrepareOutcome==S7pHandoffSourceVerified&&C->Flags==0x1F&&C->VectorReadback==C->ResidentVbar&&
 C->StackReadback==S7P_CPU_STACK_TOP&&C->FatalCode==0&&C->MemoryCalls==0&&C->FirstFailure==0&&
 C->MaskReadbackFailure==0&&C->PublishArmed==1&&C->PublishObserved==1&&C->PrepFreshVerified==2,26);
 S6Publish(90,EFI_SUCCESS);Stop(EFI_SUCCESS,0);return EFI_ABORTED;
}
