/** Resident services and real loader ExitBootServices handoff. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage6Common.h"
#include "S7pCpuArch.h"
#include "S7pTimerArch.h"
#include "S7pConsole.h"
#include "S7pAcpiCore.h"
#include "../Variables/S7pBootstrapVariables.h"
#include "../Core/S7pOwnedEntry.h"
#include <Guid/GlobalVariable.h>
#include <Guid/Acpi.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/HiiDatabase.h>
#include <Protocol/HiiFont.h>
#include <Protocol/HiiString.h>
#include <Protocol/HiiConfigRouting.h>
#include <Protocol/Metronome.h>
#include "../../../Stage2/gts7xlwifi/Timer/S7pCounter.h"
#include "S7pWindowsEntry.h"
#include "WindowsInput.h"
#include "../../../Stage2/gts7xlwifi/RamMedia/S7pRamMedia.h"
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DiskIo.h>
#include <Protocol/UnicodeCollation.h>
#include <Protocol/Runtime.h>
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
STATIC S7P_ENTRY_RECORD *mWindows=(VOID *)(UINTN)S7P_ENTRY_RECORD_ADDRESS;
STATIC CONST S7P_VAR_RECORD *mVariables;
// Caller-owned persistent evidence; no checkpoint page or handoff record is reused.
STATIC S7P_PSCI_QUERY_RECORD mPsci;
STATIC CONST volatile S7P_ACPI_RECORD *mAcpi;

// Bounded, completed records only. This counts the retained target reads,
// not all calls ever made, and does not infer a Windows boot.
STATIC VOID ObserveVariableReads(VOID)
{
 S6_RECORD *R=S6Record();UINTN I;UINT64 Total,Floor,Latest=0;
 CONST S7P_VAR_CALL *Call;
 if(mVariables==NULL){return;}
 Total=mVariables->CallCount;Floor=Total>16?Total-16:0;
 R->VariablesObservedCalls=0;R->VariablesTargetReadObserved=0;
 R->VariablesLastCaller=0;R->VariablesLastStatus=0;
 for(I=0;I<16;I++){
  Call=&mVariables->Calls[I];
  if(Call->Sequence<=Floor||Call->Sequence>Total||(Call->Sequence-1)%16!=I||Call->Operation!=1){continue;}
  if(Call->CallerPc<mWindows->ImageBase||Call->CallerPc-mWindows->ImageBase>=mWindows->ImageSize){continue;}
  R->VariablesObservedCalls++;R->VariablesTargetReadObserved=1;
  if(Call->Sequence>Latest){Latest=Call->Sequence;R->VariablesLastCaller=Call->CallerPc;R->VariablesLastStatus=Call->Status;}
 }
}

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
STATIC EFI_RUNTIME_ARCH_PROTOCOL *mRuntime;
STATIC EFI_LOADED_IMAGE_PROTOCOL *mSelf;
STATIC EFI_HANDLE mParent,mCpuHandle,mTimerHandle;
STATIC EFI_EVENT mCpuNotify,mTimerNotify;
STATIC VOID *mCpuRegistration,*mTimerRegistration;
STATIC BOOLEAN mResidentInstalled,mPublicationStarted,mTimerInstalled;
STATIC EFI_GUID mRuntimeFile={0xb601f8c4,0x43b7,0x4784,{0x95,0xb1,0xf4,0x22,0x6c,0xb4,0x0c,0xee}};

STATIC BOOLEAN PoolRange(UINT64 Base,UINT64 Size)
{return Size!=0&&Base>=S7P_ENTRY_POOL_BASE&&Base<S7P_ENTRY_POOL_END&&Size<=S7P_ENTRY_POOL_END-Base;}
STATIC BOOLEAN ImageRange(CONST EFI_LOADED_IMAGE_PROTOCOL *Loaded,UINT64 Address,UINT64 Bytes)
{
 UINT64 Base=(UINTN)Loaded->ImageBase,Size=Loaded->ImageSize;
 return Bytes!=0&&Address>=Base&&Address-Base<Size&&Bytes<=Size-(Address-Base);
}
// Local calculation remains available after the real Core has zeroed gBS.
STATIC UINT32 LocalCrc(CONST VOID *Data,UINTN Size,UINTN ZeroOffset,UINTN ZeroSize)
{
 CONST UINT8 *P=Data;UINT32 C=0xFFFFFFFFU;UINTN I,J;UINT8 B;
 for(I=0;I<Size;I++){
  B=(I>=ZeroOffset&&I-ZeroOffset<ZeroSize)?0:P[I];C^=B;
  for(J=0;J<8;J++){C=(C>>1)^((C&1)?0xEDB88320U:0);}
 }return ~C;
}
STATIC BOOLEAN TableCrc(EFI_TABLE_HEADER *H,UINTN Size,UINT64 *Result)
{
 UINT32 C;
 if(H==NULL||H->HeaderSize!=Size||H->Reserved!=0){return FALSE;}
 C=LocalCrc(H,Size,OFFSET_OF(EFI_TABLE_HEADER,CRC32),sizeof(H->CRC32));
 *Result=C;return C==H->CRC32;
}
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
STATIC VOID Show(BOOLEAN Returned)
{
 S6_RECORD *R=S6Record();S7P_ENTRY_RECORD *W=mWindows;EFI_STATUS S;
 ObserveVariableReads();
 S=S6Text(0,Returned?"MICROSOFT ENTRY WITH NATIVE PSCI AND ACPI":"PSCI ACPI OR MICROSOFT DIAGNOSTIC STOP",255,Returned?220:96,64);
 if(!EFI_ERROR(S)){S=S6Pair(1,"WIN STATE",(UINT32)W->State,"CHECK FAIL",(UINT32)R->FailedCheck);}
 if(!EFI_ERROR(S)){S=S6Pair(2,"START ATTEMPT",(UINT32)W->StartAttempted,"RETURNED",(UINT32)W->StartReturned);}
 if(!EFI_ERROR(S)){S=S6Hex(3,"MICROSOFT RETURN STATUS",W->StartStatus);}
 if(!EFI_ERROR(S)){S=S6Pair(4,"PSCI READY",(UINT32)R->PsciReady,"ACPI READY",(UINT32)R->AcpiReady);}
 if(!EFI_ERROR(S)){S=S6Pair(5,"SMCCC",(UINT32)R->PsciSmcccVersion,"PSCI",(UINT32)R->PsciVersion);}
 if(!EFI_ERROR(S)){S=S6Hex(6,"PSCI QUERY STATUS",R->PsciQueryStatus);}
 if(!EFI_ERROR(S)){S=S6Hex(7,"ACPI INSTALL STATUS",R->AcpiInstallStatus);}
 if(!EFI_ERROR(S)){S=S6Pair(8,"ARM BOOT ARCH",(UINT32)R->AcpiArmBootArch,"TYPE9 PAGES",mAcpi==NULL?0:(UINT32)mAcpi->AllocationPages);}
 if(!EFI_ERROR(S)){S=S6Hex(9,"RSDP",R->AcpiRsdpAddress);}
 if(!EFI_ERROR(S)){S=S6Pair(10,"PSCI RETURNED",(UINT32)mPsci.ReturnedCalls,"VALIDATED",(UINT32)mPsci.ValidatedCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(11,"TIMER PERIOD",(UINT32)mTimerRecord->EffectivePeriod,"IRQ",(UINT32)mTimerRecord->IrqEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(12,"FINAL DAIF",(UINT32)R->DaifFinal,"TERM STOP",(UINT32)R->TerminalStopped);}
 if(!EFI_ERROR(S)){S=S6Pair(13,"GATES",(UINT32)R->ControllerGateFlags,"CPU FAIL",(UINT32)mCpuRecord->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(14,"RETURN STATE",(UINT32)((CONST S7P_OWNED_ENTRY_RECORD *)(UINTN)S7P_OWNED_ENTRY_ADDRESS)->State,"RESTORED",(UINT32)((CONST S7P_OWNED_ENTRY_RECORD *)(UINTN)S7P_OWNED_ENTRY_ADDRESS)->RestoreVerified);}
 if(!EFI_ERROR(S)){S=S6Hex(15,"RETURN FLAGS",((CONST S7P_OWNED_ENTRY_RECORD *)(UINTN)S7P_OWNED_ENTRY_ADDRESS)->Flags);}
 if(!EFI_ERROR(S)){S=S6Pair(16,"ACPI CRC",(UINT32)R->AcpiTablesCrc,"IRQ RESTORED",(UINT32)R->PsciIrqRestored);}
 if(!EFI_ERROR(S)){S=S6Hex(17,"ACPI RECORD",R->AcpiRecordAddress);}
 if(!EFI_ERROR(S)){S=S6Pair(18,"STAGE",(UINT32)R->Stage,"STATUS",(UINT32)R->Status);}
 if(!EFI_ERROR(S)){S=S6Text(19,"DIAGNOSTIC ACPI ONLY - NO WINDOWS BOOT",80,220,255);}R->DisplayStatus=S;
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
// All paths stay resident. This routine never calls a boot service, even before
// exit, so the child's first EBS attempt creates no forbidden cleanup path.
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
 S6Publish(255,EFI_ERROR(Status)?Status:EFI_ABORTED);Show(FALSE);CpuDeadLoop();UNREACHABLE();
}
#define REQUIRE(Condition,Id) do{if(!(Condition)){Stop(EFI_COMPROMISED_DATA,Id);}S6Record()->PassedChecks|=1ULL<<((Id)-1);}while(0)

// Only the query backend calls SMC. All ten operations are read-only version /
// feature requests. No boot service is called while the query has IRQ masked.
STATIC EFI_STATUS PreparePsciEvidence(VOID)
{
 S6_RECORD *R=S6Record();EFI_STATUS Status;UINT16 Arm=0;
 UINT64 Vbar=Stage6ReadVbar();BOOLEAN Irq=FALSE;
 R->PsciRecordAddress=(UINTN)&mPsci;R->PsciRecordSize=sizeof(mPsci);
 R->PsciBeforeDaif=Stage6ReadDaif();
 if(R->PsciBeforeDaif!=0x340||!S7pCpuCheckResident()||!S7pTimerCheckStopped()||
  Vbar!=mCpuRecord->ResidentVbar||!ImageRange(mSelf,(UINTN)&mPsci,sizeof(mPsci))){return EFI_COMPROMISED_DATA;}
 Status=mCpu->GetInterruptState(mCpu,&Irq);if(EFI_ERROR(Status)||!Irq){return EFI_COMPROMISED_DATA;}
 Status=mCpu->DisableInterrupt(mCpu);R->PsciMaskedDaif=Stage6ReadDaif();
 if(EFI_ERROR(Status)||R->PsciMaskedDaif!=0x3C0){return EFI_COMPROMISED_DATA;}
 Status=S7pPsciQueryRun(&mPsci,sizeof(mPsci));R->PsciQueryStatus=Status;
 R->PsciSmcccVersion=mPsci.SmcccVersion32;R->PsciVersion=mPsci.PsciVersion32;
 if(EFI_ERROR(Status)){return Status;}
 Status=S7pPsciGetDiagnosticArmBootArch(&mPsci,&Arm);
 if(EFI_ERROR(Status)||Arm!=1||Stage6ReadDaif()!=0x3C0||Stage6ReadVbar()!=Vbar||
  mPsci.InitialVbar!=Vbar||mPsci.InitialSp0!=S7P_CPU_STACK_TOP||
  !S7pCpuCheckResident()||FreshGateFlags()!=31){return EFI_COMPROMISED_DATA;}
 R->PsciArmBootArch=Arm;R->PsciContextVerified=1;
 // Restore exactly the pre-query interrupt state through the owned CPU service.
 Status=mCpu->EnableInterrupt(mCpu);R->PsciAfterDaif=Stage6ReadDaif();
 if(EFI_ERROR(Status)||R->PsciAfterDaif!=R->PsciBeforeDaif||
  !S7pCpuCheckResident()||!S7pTimerCheckStopped()){return EFI_COMPROMISED_DATA;}
 R->PsciIrqRestored=1;R->PsciReady=1;return EFI_SUCCESS;
}

STATIC EFI_STATUS PrepareAcpiDiscovery(VOID)
{
 S6_RECORD *R=S6Record();EFI_STATUS Status;UINTN Bytes=0;
 Status=S7pAcpiInstall(mParent,gST,&mPsci);R->AcpiInstallStatus=Status;
 mAcpi=S7pAcpiGetRecord(&Bytes);R->AcpiRecordAddress=(UINTN)mAcpi;R->AcpiRecordSize=Bytes;
 if(EFI_ERROR(Status)){return Status;}
 if(Bytes!=sizeof(*mAcpi)||!ImageRange(mSelf,(UINTN)mAcpi,Bytes)||
  mAcpi->Magic!=S7P_ACPI_MAGIC||mAcpi->Revision!=1||mAcpi->Bytes!=Bytes||
  mAcpi->State!=S7P_ACPI_STATE_READY||mAcpi->Failure||mAcpi->Ready!=1||
  mAcpi->ParentHandle!=(UINTN)mParent||mAcpi->SystemTable!=(UINTN)gST||
  mAcpi->PsciRecordAddress!=(UINTN)&mPsci||mAcpi->PsciRecordBytes!=sizeof(mPsci)){
  return EFI_COMPROMISED_DATA;
 }
 R->AcpiReady=1;R->AcpiRsdpAddress=mAcpi->RsdpAddress;R->AcpiXsdtAddress=mAcpi->XsdtAddress;
 R->AcpiFadtAddress=mAcpi->FadtAddress;R->AcpiDsdtAddress=mAcpi->DsdtAddress;
 R->AcpiAllocationBase=mAcpi->AllocationBase;R->AcpiAllocationBytes=mAcpi->AllocationBytes;
 R->AcpiArmBootArch=mAcpi->ArmBootArch;R->AcpiPrivateHandle=mAcpi->PrivateHandle;
 R->AcpiPrivateInterface=mAcpi->PrivateInterface;R->AcpiTablesCrc=mAcpi->TablesCrc;
 R->AcpiConfigTableAddress=mAcpi->ConfigTableAddress;R->AcpiConfigTableEntries=mAcpi->ConfigTableEntries;
 return EFI_SUCCESS;
}

STATIC BOOLEAN AcpiOwnershipValid(VOID)
{
 EFI_GUID Private=S7P_ACPI_OWNERSHIP_GUID;VOID *Interface=NULL;UINTN I,Count=0;
 S7P_ACPI_OWNERSHIP Expected;UINT16 Arm=0;UINT32 Crc=0;
 if(mAcpi==NULL||mAcpi->Ready!=1||mAcpi->ArmBootArch!=1||
  mAcpi->PrivateInterfaceBytes!=sizeof(Expected)||
  !ImageRange(mSelf,mAcpi->PrivateInterface,sizeof(Expected))||
  !S7pAcpiAllocationValid(mAcpi->AllocationBase,mAcpi->AllocationBytes)||
  !S7pAcpiGraphValid((VOID *)(UINTN)mAcpi->AllocationBase,mAcpi->AllocationBytes,mAcpi->AllocationBase,1)||
  EFI_ERROR(S7pPsciGetDiagnosticArmBootArch(&mPsci,&Arm))||Arm!=1){return FALSE;}
 if(EFI_ERROR(gBS->HandleProtocol((EFI_HANDLE)(UINTN)mAcpi->PrivateHandle,&Private,&Interface))||
  (UINTN)Interface!=mAcpi->PrivateInterface){return FALSE;}
 ZeroMem(&Expected,sizeof(Expected));Expected.Magic=S7P_ACPI_MAGIC;Expected.Revision=1;
 Expected.Bytes=sizeof(Expected);Expected.ParentHandle=(UINTN)mParent;
 Expected.RecordAddress=(UINTN)mAcpi;Expected.RecordBytes=sizeof(*mAcpi);
 Expected.PsciRecordAddress=(UINTN)&mPsci;Expected.AllocationBase=mAcpi->AllocationBase;
 Expected.AllocationBytes=mAcpi->AllocationBytes;Expected.RsdpAddress=mAcpi->AllocationBase;
 Expected.XsdtAddress=mAcpi->AllocationBase+64;Expected.FadtAddress=mAcpi->AllocationBase+128;
 Expected.DsdtAddress=mAcpi->AllocationBase+416;Expected.ArmBootArch=1;
 if(CompareMem(Interface,&Expected,sizeof(Expected))!=0||
  gST->NumberOfTableEntries>64||!PoolRange((UINTN)gST->ConfigurationTable,
   gST->NumberOfTableEntries*sizeof(EFI_CONFIGURATION_TABLE))){return FALSE;}
 for(I=0;I<gST->NumberOfTableEntries;I++){
  EFI_CONFIGURATION_TABLE *Table=&gST->ConfigurationTable[I];
  if(CompareGuid(&Table->VendorGuid,&gEfiAcpi10TableGuid)){return FALSE;}
  if(CompareGuid(&Table->VendorGuid,&gEfiAcpi20TableGuid)){
   if((UINTN)Table->VendorTable!=Expected.RsdpAddress){return FALSE;}Count++;
  }
 }
 if(EFI_ERROR(gBS->CalculateCrc32((VOID *)(UINTN)Expected.AllocationBase,
  Expected.AllocationBytes,&Crc))||Crc!=mAcpi->TablesCrc){return FALSE;}
 return Count==1&&mAcpi->ConfigMatches==1&&mAcpi->MapValid==1&&
  mAcpi->ReclaimCoveredBytes==65536&&mAcpi->CompleteCalls==1;
}

STATIC EFI_STATUS LoadOwnedFile(EFI_GUID *File,EFI_MEMORY_TYPE CodeType,EFI_MEMORY_TYPE DataType,
 EFI_HANDLE *Image,EFI_LOADED_IMAGE_PROTOCOL **Loaded)
{
 EFI_DEVICE_PATH_PROTOCOL *ParentPath,*Path;MEDIA_FW_VOL_FILEPATH_DEVICE_PATH Node;
 EFI_GUID *Actual;EFI_STATUS Status;
 *Image=NULL;*Loaded=NULL;
 Status=gBS->HandleProtocol(mSelf->DeviceHandle,&gEfiDevicePathProtocolGuid,(VOID **)&ParentPath);
 if(EFI_ERROR(Status)||!IsDevicePathValid(ParentPath,4096)){return EFI_COMPROMISED_DATA;}
 EfiInitializeFwVolDevicepathNode(&Node,File);Path=AppendDevicePathNode(ParentPath,(EFI_DEVICE_PATH_PROTOCOL *)&Node);
 if(Path==NULL){return EFI_OUT_OF_RESOURCES;}
 Status=gBS->LoadImage(FALSE,mParent,Path,NULL,0,Image);FreePool(Path);
 if(EFI_ERROR(Status)){if(*Image!=NULL){gBS->UnloadImage(*Image);}return Status;}
 Status=gBS->HandleProtocol(*Image,&gEfiLoadedImageProtocolGuid,(VOID **)Loaded);
 if(EFI_ERROR(Status)||*Loaded==NULL){return EFI_COMPROMISED_DATA;}
 if(!IsDevicePathValid((*Loaded)->FilePath,sizeof(MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)+END_DEVICE_PATH_LENGTH)){
  return EFI_COMPROMISED_DATA;
 }
 Actual=EfiGetNameGuidFromFwVolDevicePathNode((CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)(*Loaded)->FilePath);
 if(Actual==NULL||!CompareGuid(Actual,File)||!IsDevicePathEnd(NextDevicePathNode((*Loaded)->FilePath))||
  (*Loaded)->ParentHandle!=mParent||(*Loaded)->DeviceHandle!=mSelf->DeviceHandle||
  (*Loaded)->ImageCodeType!=CodeType||(*Loaded)->ImageDataType!=DataType||
  !PoolRange((UINTN)(*Loaded)->ImageBase,(*Loaded)->ImageSize)){return EFI_COMPROMISED_DATA;}
 return EFI_SUCCESS;
}
STATIC EFI_STATUS PrepareVariables(VOID)
{
 EFI_GUID File=S7P_VAR_FILE_GUID,Private=S7P_VAR_PRIVATE_GUID,Global=EFI_GLOBAL_VARIABLE;
 EFI_STATUS Status;EFI_HANDLE Image,*Handles=NULL,PrivateHandle;UINTN Count,N;
 EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;S7P_VAR_PRIVATE *Info=NULL;
 EFI_RUNTIME_SERVICES Previous;CONST S7P_VAR_RECORD *V;UINT32 Attributes;UINT8 Value;
 S6_RECORD *R=S6Record();
 CopyMem(&Previous,gST->RuntimeServices,sizeof(Previous));
 Status=LoadOwnedFile(&File,EfiRuntimeServicesCode,EfiRuntimeServicesData,&Image,&Loaded);
 R->VariablesInstallStatus=Status;if(EFI_ERROR(Status)){return Status;}
 R->VariablesImageHandle=(UINTN)Image;R->VariablesCodeBase=(UINTN)Loaded->ImageBase;
 R->VariablesCodeSize=Loaded->ImageSize;
 Status=gBS->StartImage(Image,NULL,NULL);R->VariablesInstallStatus=Status;
 if(EFI_ERROR(Status)){return Status;}
 Status=gBS->LocateHandleBuffer(ByProtocol,&Private,NULL,&Count,&Handles);
 if(EFI_ERROR(Status)){return Status;}
 if(Count!=1){FreePool(Handles);return EFI_COMPROMISED_DATA;}
 PrivateHandle=Handles[0];FreePool(Handles);
 Status=gBS->HandleProtocol(PrivateHandle,&Private,(VOID **)&Info);
 if(EFI_ERROR(Status)||!PoolRange((UINTN)Info,sizeof(*Info))||!ImageRange(Loaded,(UINTN)Info,sizeof(*Info))||Info->Revision!=1||Info->Size!=sizeof(*Info)){
  return EFI_COMPROMISED_DATA;
 }
 V=Info->Record;
 if(!PoolRange((UINTN)V,sizeof(*V))||(UINTN)V<(UINTN)Loaded->ImageBase||
 (UINTN)V-(UINTN)Loaded->ImageBase>Loaded->ImageSize||
 sizeof(*V)>Loaded->ImageSize-((UINTN)V-(UINTN)Loaded->ImageBase)||
 V->Magic!=S7P_VAR_MAGIC||V->Version!=1||V->Size!=sizeof(*V)||V->State!=2||V->Installed!=1||V->InstallStatus!=EFI_SUCCESS||
 V->ImageHandle!=(UINTN)Image||V->PrivateHandle!=(UINTN)PrivateHandle||V->ImageBase!=(UINTN)Loaded->ImageBase||
 V->ImageSize!=Loaded->ImageSize||V->ImageCodeType!=EfiRuntimeServicesCode||V->ImageDataType!=EfiRuntimeServicesData||
 V->RuntimeTable!=(UINTN)gST->RuntimeServices||V->RuntimeTableCrc!=gST->RuntimeServices->Hdr.CRC32||
 V->PreviousGet!=(UINTN)Previous.GetVariable||V->PreviousNext!=(UINTN)Previous.GetNextVariableName||
 V->PreviousSet!=(UINTN)Previous.SetVariable||V->PreviousQuery!=(UINTN)Previous.QueryVariableInfo||
 V->GetPointer!=(UINTN)gST->RuntimeServices->GetVariable||V->NextPointer!=(UINTN)gST->RuntimeServices->GetNextVariableName||
 V->SetPointer!=(UINTN)gST->RuntimeServices->SetVariable||V->QueryPointer!=(UINTN)gST->RuntimeServices->QueryVariableInfo||
 !ImageRange(Loaded,V->GetPointer,4)||!ImageRange(Loaded,V->NextPointer,4)||
 !ImageRange(Loaded,V->SetPointer,4)||!ImageRange(Loaded,V->QueryPointer,4)||
 ((V->GetPointer|V->NextPointer|V->SetPointer|V->QueryPointer)&3)||
 V->StandardArchInstalled||V->WriteArchInstalled||V->NonVolatileWrites||V->WriteSuccesses||V->CallCount||V->CleanupStatus){
  return EFI_COMPROMISED_DATA;
 }
 if(!TableCrc(&gST->RuntimeServices->Hdr,sizeof(*gST->RuntimeServices),&R->CrcRuntime)){return EFI_CRC_ERROR;}
 mVariables=V;R->VariablesRecordAddress=(UINTN)V;R->VariablesRecordSize=sizeof(*V);
 N=1;Attributes=0;Value=0;
 Status=gST->RuntimeServices->GetVariable(L"SetupMode",&Global,&Attributes,&N,&Value);
 if(EFI_ERROR(Status)||N!=1||Attributes!=S7P_VAR_ATTRIBUTES||Value!=1){return EFI_COMPROMISED_DATA;}
 N=1;Attributes=0;Value=0xA5;
 Status=gST->RuntimeServices->GetVariable(L"SecureBoot",&Global,&Attributes,&N,&Value);
 if(EFI_ERROR(Status)||N!=1||Attributes!=S7P_VAR_ATTRIBUTES||Value!=0){return EFI_COMPROMISED_DATA;}
 if(V->CallCount!=2||V->GetCalls!=2||V->NextCalls||V->SetCalls||V->QueryCalls){return EFI_COMPROMISED_DATA;}
 R->VariablesSelfTestCalls=V->CallCount;R->VariablesReady=1;return EFI_SUCCESS;
}
STATIC EFI_GUID mMediaFile=S7P_RAM_MEDIA_DRIVER_GUID;
STATIC EFI_GUID mMediaMarker=S7P_RAM_MEDIA_INFO_GUID;
STATIC EFI_GUID mEnglishFile={0xcd3bafb6,0x50fb,0x4fe8,{0x8e,0x4e,0xab,0x74,0xd2,0xc1,0xa6,0x00}};
STATIC EFI_GUID mDiskFile={0x6b38f7b4,0xad98,0x40e9,{0x90,0x93,0xac,0xa2,0xb5,0xa2,0x53,0xc4}};
STATIC EFI_GUID mFatFile={0x961578fe,0xb6b7,0x44c3,{0xaf,0x35,0x6b,0xc7,0x05,0xcd,0x2b,0x1f}};
STATIC EFI_STATUS StartFilesystemDriver(EFI_GUID *Guid,EFI_HANDLE *Image)
{
 EFI_LOADED_IMAGE_PROTOCOL *Loaded;EFI_STATUS Status;
 Status=LoadOwnedFile(Guid,EfiBootServicesCode,EfiBootServicesData,Image,&Loaded);
 return EFI_ERROR(Status)?Status:gBS->StartImage(*Image,NULL,NULL);
}
STATIC EFI_STATUS ConnectFilesystemDriver(EFI_HANDLE Controller,EFI_HANDLE Driver,EFI_GUID *Protocol,VOID **Interface)
{
 EFI_HANDLE Drivers[2];EFI_STATUS Status;
 *Interface=NULL;Status=gBS->HandleProtocol(Controller,Protocol,Interface);
 if(!EFI_ERROR(Status)&&*Interface!=NULL){return EFI_SUCCESS;}
 Drivers[0]=Driver;Drivers[1]=NULL;gBS->ConnectController(Controller,Drivers,NULL,FALSE);
 *Interface=NULL;Status=gBS->HandleProtocol(Controller,Protocol,Interface);
 return EFI_ERROR(Status)?Status:(*Interface==NULL?EFI_COMPROMISED_DATA:EFI_SUCCESS);
}
STATIC EFI_STATUS ValidateMedia (EFI_HANDLE Handle, S7P_RAM_MEDIA_INFO **Info)
{
  EFI_GUID Guid = S7P_RAM_MEDIA_INFO_GUID;
  EFI_BLOCK_IO_PROTOCOL *Block;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  S7P_RAM_MEDIA_INFO *Media;
  EFI_STATUS Status;
  VENDOR_DEVICE_PATH *Vendor;
  if (Handle == NULL || Info == NULL) { return EFI_INVALID_PARAMETER; }
  *Info = NULL;
  Status = gBS->HandleProtocol (Handle, &Guid, (VOID **)&Media);
  if (EFI_ERROR (Status) || Media == NULL) { return EFI_NOT_FOUND; }
  if (Media->Signature != SIGNATURE_32 ('S','7','R','2') || Media->Revision != 1 ||
      Media->StructureSize != sizeof (*Media) || Media->BlockSize != 512 ||
      Media->MediaId != 0x53375232U || Media->Flags != 1 ||
      Media->ByteSize != 0x800000 || Media->Reserved != 0) {
    return EFI_COMPROMISED_DATA;
  }
  Status = gBS->HandleProtocol (Handle, &gEfiBlockIoProtocolGuid, (VOID **)&Block);
  if (EFI_ERROR (Status) || Block == NULL || Block->Media == NULL ||
      !Block->Media->MediaPresent || !Block->Media->ReadOnly ||
      Block->Media->LogicalPartition || Block->Media->BlockSize != 512 ||
      Block->Media->MediaId != Media->MediaId || Block->Media->LastBlock != 0x3FFF ||
      Block->ReadBlocks == NULL) { return EFI_COMPROMISED_DATA; }
  Status = gBS->HandleProtocol (Handle, &gEfiDevicePathProtocolGuid, (VOID **)&Path);
  if (EFI_ERROR (Status) || !IsDevicePathValid (Path, sizeof (VENDOR_DEVICE_PATH) + END_DEVICE_PATH_LENGTH) ||
      DevicePathType (Path) != HARDWARE_DEVICE_PATH || DevicePathSubType (Path) != HW_VENDOR_DP ||
      DevicePathNodeLength (Path) != sizeof (VENDOR_DEVICE_PATH) ||
      !IsDevicePathEnd (NextDevicePathNode (Path))) { return EFI_COMPROMISED_DATA; }
  Vendor = (VENDOR_DEVICE_PATH *)Path;
  if (!CompareGuid (&Vendor->Guid, &Guid)) { return EFI_COMPROMISED_DATA; }
  *Info = Media;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS PrepareWindowsMedia(EFI_HANDLE *Controller)
{
 EFI_HANDLE Image,*Handles;EFI_STATUS Status;UINTN Count;
 S7P_RAM_MEDIA_INFO *Info;VOID *Interface;S6_RECORD *R=S6Record();
 S6Publish(66,EFI_NOT_READY);Status=StartFilesystemDriver(&mMediaFile,&Image);if(EFI_ERROR(Status)){return Status;}
 Status=gBS->LocateHandleBuffer(ByProtocol,&mMediaMarker,NULL,&Count,&Handles);
 if(EFI_ERROR(Status)){return Status;}
 if(Count!=1){FreePool(Handles);return EFI_COMPROMISED_DATA;}
 *Controller=Handles[0];FreePool(Handles);Status=ValidateMedia(*Controller,&Info);
 if(EFI_ERROR(Status)){return Status;}
 if(Info->ImageCrc32!=S7P_WINDOWS_MEDIA_CRC32){return EFI_CRC_ERROR;}
 R->WindowsMediaHandle=(UINTN)*Controller;R->WindowsMediaBytes=Info->ByteSize;
 R->WindowsMediaCrc=Info->ImageCrc32;R->WindowsMediaReadOnly=1;
 S6Publish(67,EFI_NOT_READY);Status=StartFilesystemDriver(&mEnglishFile,&Image);if(EFI_ERROR(Status)){return Status;}
 Status=gBS->LocateProtocol(&gEfiUnicodeCollation2ProtocolGuid,NULL,&Interface);
 if(EFI_ERROR(Status)||Interface==NULL){return EFI_NOT_FOUND;}
 S6Publish(68,EFI_NOT_READY);Status=StartFilesystemDriver(&mDiskFile,&Image);if(EFI_ERROR(Status)){return Status;}
 S6Publish(69,EFI_NOT_READY);Status=ConnectFilesystemDriver(*Controller,Image,&gEfiDiskIoProtocolGuid,&Interface);
 if(EFI_ERROR(Status)){return Status;}
 S6Publish(70,EFI_NOT_READY);Status=StartFilesystemDriver(&mFatFile,&Image);if(EFI_ERROR(Status)){return Status;}
 S6Publish(71,EFI_NOT_READY);return ConnectFilesystemDriver(*Controller,Image,&gEfiSimpleFileSystemProtocolGuid,&Interface);
}
STATIC EFI_GUID mHiiFile={0x348c4d62,0xbfbd,0x4882,{0x9e,0xce,0xc8,0x0b,0xb1,0xc4,0x78,0x3b}};
STATIC EFI_GUID mConsoleFile={0xcccb0c28,0x4b24,0x11d5,{0x9a,0x5a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
STATIC EFI_GUID mCounterFile={0x220ca2e5,0xb887,0x4086,{0x91,0xac,0x37,0x3e,0x57,0x3f,0x41,0x13}};
STATIC EFI_STATUS PrepareBootConsole(EFI_HANDLE Controller)
{
 EFI_HANDLE HiiImage,ConsoleImage;EFI_STATUS Status;EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Original=NULL;
 VOID *Interface=NULL;UINTN I,Bytes;CONST S7P_CONSOLE_RECORD *Log;
 EFI_GUID *Required[]={&gEfiHiiDatabaseProtocolGuid,&gEfiHiiFontProtocolGuid,&gEfiHiiStringProtocolGuid,&gEfiHiiConfigRoutingProtocolGuid};
 Status=StartFilesystemDriver(&mHiiFile,&HiiImage);if(EFI_ERROR(Status)){return Status;}
 for(I=0;I<ARRAY_SIZE(Required);I++){
  Interface=NULL;Status=gBS->LocateProtocol(Required[I],NULL,&Interface);
  if(EFI_ERROR(Status)||!PoolRange((UINTN)Interface,sizeof(VOID *))){return EFI_COMPROMISED_DATA;}
 }
 Status=StartFilesystemDriver(&mConsoleFile,&ConsoleImage);if(EFI_ERROR(Status)){return Status;}
 Status=ConnectFilesystemDriver(Controller,ConsoleImage,&gEfiSimpleTextOutProtocolGuid,(VOID **)&Original);
 if(EFI_ERROR(Status)||!PoolRange((UINTN)Original,sizeof(*Original))){return EFI_COMPROMISED_DATA;}
 Status=Original->SetMode(Original,0);if(EFI_ERROR(Status)){return Status;}
 Status=Original->SetAttribute(Original,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));if(EFI_ERROR(Status)){return Status;}
 Status=Original->EnableCursor(Original,FALSE);if(EFI_ERROR(Status)){return Status;}
 Status=S7pConsoleInstall(gST,Controller,Original,Controller);S6Record()->ConsoleInstallStatus=Status;
 if(EFI_ERROR(Status)){return Status;}
 Log=S7pConsoleGetRecord(&Bytes);S6Record()->ConsoleRecordAddress=(UINTN)Log;S6Record()->ConsoleRecordSize=Bytes;
 if(!PoolRange((UINTN)Log,Bytes)||Bytes!=S7P_CONSOLE_LOG_BYTES||Log->Installed!=1||
  gST->ConOut==NULL||gST->ConIn==NULL||gST->StdErr!=gST->ConOut){return EFI_COMPROMISED_DATA;}
 Status=gST->ConOut->OutputString(gST->ConOut,L"STAGE6G: STARTING MICROSOFT BOOT MANAGER\r\n");
 if(!EFI_ERROR(Status)){S6Record()->ConsoleReady=1;}return Status;
}
STATIC EFI_STATUS PrepareBootCounter(VOID)
{
 EFI_STATUS Status;EFI_HANDLE Image;EFI_METRONOME_ARCH_PROTOCOL *Metro=NULL;
 EFI_GUID Guid=S7P_COUNTER_PROTOCOL_GUID;S7P_COUNTER_PROTOCOL *Counter=NULL;UINT64 Before=0,After=0;
 Status=StartFilesystemDriver(&mCounterFile,&Image);S6Record()->MetronomeStatus=Status;
 if(EFI_ERROR(Status)){return Status;}S6Record()->MetronomeImageHandle=(UINTN)Image;
 Status=gBS->LocateProtocol(&gEfiMetronomeArchProtocolGuid,NULL,(VOID **)&Metro);
 if(EFI_ERROR(Status)||!PoolRange((UINTN)Metro,sizeof(*Metro))||Metro->TickPeriod!=S7P_COUNTER_TICK_PERIOD||Metro->WaitForTick==NULL){return EFI_COMPROMISED_DATA;}
 Status=gBS->LocateProtocol(&Guid,NULL,(VOID **)&Counter);
 if(EFI_ERROR(Status)||!PoolRange((UINTN)Counter,sizeof(*Counter))||Counter->ReadCounter==NULL||
 Counter->Record!=(VOID *)(UINTN)S7P_COUNTER_RECORD_ADDRESS||Counter->Record->Installed!=1||Counter->Record->Failures!=0||Counter->Frequency!=S6Record()->Frequency){return EFI_COMPROMISED_DATA;}
 Status=Counter->ReadCounter(Counter,&Before);if(EFI_ERROR(Status)){return Status;}
 Status=gBS->Stall(2000);S6Record()->StallProbeStatus=Status;if(EFI_ERROR(Status)){return Status;}
 Status=Counter->ReadCounter(Counter,&After);if(EFI_ERROR(Status)){return Status;}
 S6Record()->StallProbeTicks=After-Before;
 if(After-Before<Counter->Frequency/500||Counter->Record->Failures!=0||Counter->Record->LastWaitStatus!=EFI_SUCCESS){return EFI_DEVICE_ERROR;}
 return EFI_SUCCESS;
}
STATIC NORETURN VOID EFIAPI EntryTerminal(S7P_ENTRY_RECORD *W,EFI_STATUS Status)
{
 S6_RECORD *R=S6Record();R->WindowsProbeStatus=Status;
 if(W!=mWindows){Stop(EFI_COMPROMISED_DATA,46);}
 R->TimerTerminal=S7pTimerTerminalStop(0);R->TerminalStopped=S7pCpuTerminalStop(0);
 R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();R->ControllerGateFlags=FreshGateFlags();
 if(!R->TimerTerminal||!R->TerminalStopped||R->ControllerGateFlags!=31){Stop(EFI_DEVICE_ERROR,47);}
 R->EndCounter=Stage6ReadCounter();S6Publish(W->EbsBoundaryStopped?102:101,Status);
 Show(W->StartReturned==1);CpuDeadLoop();UNREACHABLE();
}
EFI_STATUS EFIAPI Stage6RunnerEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *SystemTable)
{
 S6_RECORD *R=S6Record();S7P_CPU_RECORD *C=mCpuRecord;S7P_TIMER_RECORD *T=mTimerRecord;
 S7P_IRQ_EVIDENCE *P=(VOID *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;EFI_STATUS Status;
 EFI_HANDLE Controller,RuntimeImage,MediaController;EFI_LOADED_IMAGE_PROTOCOL *RuntimeLoaded;
 VOID *Found=NULL;BOOLEAN Irq=FALSE;UINT64 Period;UINT32 Crc=0;
 ZeroMem(R,sizeof(*R));ZeroMem(C,sizeof(*C));ZeroMem(T,sizeof(*T));ZeroMem(mWindows,sizeof(*mWindows));ZeroMem(&mPsci,sizeof(mPsci));
 ZeroMem((VOID *)(UINTN)S7P_OWNED_ENTRY_ADDRESS,S7P_OWNED_ENTRY_BYTES);
 R->Version=1;R->Size=sizeof(*R);R->RunnerHandle=(UINTN)ImageHandle;R->CoreRaiseTplAddress=(UINTN)gBS->RaiseTPL;
 R->ActualEbsPointer=(UINTN)gBS->ExitBootServices;R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
 R->CpuAddress=S7P_CPU_ADDRESS;R->CpuSize=sizeof(*C);R->PrepAddress=S7P_IRQ_EVIDENCE_ADDRESS;R->PrepOutcome=MAX_UINT64;
 R->WindowsAddress=S7P_ENTRY_RECORD_ADDRESS;R->WindowsSize=sizeof(*mWindows);
 R->TimerAddress=S7P_TIMER_ADDRESS;R->TimerSize=sizeof(*T);
 mParent=ImageHandle;S6Publish(1,EFI_SUCCESS);Status=PrepareGop(ImageHandle,&Controller);
 if(EFI_ERROR(Status)){S6Publish(255,Status);CpuDeadLoop();}
 if(EFI_ERROR(S6ValidateGop(mGop))){S6Publish(255,EFI_COMPROMISED_DATA);CpuDeadLoop();}
 S6Clear();S6Text(0,"PREPARING MICROSOFT LOAD PROBE",255,220,80);
 Status=ReadControls();if(EFI_ERROR(Status)){Stop(Status,1);}S6Publish(15,EFI_SUCCESS);
 REQUIRE(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,1);
 REQUIRE(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,2);R->TimerAbsent=1;
 REQUIRE(gBS->LocateProtocol(&gEfiRuntimeArchProtocolGuid,NULL,&Found)==EFI_NOT_FOUND,3);
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,CpuNotify,NULL,&mCpuNotify)),4);R->NotifyCreated=1;
 REQUIRE(!EFI_ERROR(gBS->RegisterProtocolNotify(&gEfiCpuArchProtocolGuid,mCpuNotify,&mCpuRegistration)),5);R->NotifyRegistered=1;
 S6Publish(20,EFI_NOT_READY);R->PrepOutcome=S7pCpuPrepare(P);REQUIRE(R->PrepOutcome==S7pHandoffSourceVerified,6);
 Status=S7pCpuInstallResident(C,CpuFatal);R->CpuInstallStatus=Status;REQUIRE(!EFI_ERROR(Status),7);mResidentInstalled=TRUE;
 mCpu=S7pCpuGetProtocol();REQUIRE(mCpu!=NULL,8);
 R->ContextProbePassed=S7pCpuRunContextProbe();REQUIRE(R->ContextProbePassed==1&&S7pCpuCheckResident(),9);
 Status=S7pCpuBeginPublication();R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),10);
 mPublicationStarted=TRUE;S6Publish(40,EFI_NOT_READY);
 Status=gBS->InstallMultipleProtocolInterfaces(&mCpuHandle,&gEfiCpuArchProtocolGuid,mCpu,NULL);
 R->PublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),11);R->CpuPublished=1;
 REQUIRE(!EFI_ERROR(S7pCpuObservePublication()),12);R->PublicationObserved=1;
 REQUIRE(R->NotifyCalls==1&&R->NotifyMatched==1&&C->EnableCalls>0,13);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Found))&&Found==mCpu&&
  !EFI_ERROR(mCpu->GetInterruptState(mCpu,&Irq))&&Irq,14);R->CpuFound=1;R->InitialIrqState=Irq;
 REQUIRE(!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,TimerNotify,NULL,&mTimerNotify)),15);R->TimerNotifyCreated=1;
 REQUIRE(!EFI_ERROR(gBS->RegisterProtocolNotify(&gEfiTimerArchProtocolGuid,mTimerNotify,&mTimerRegistration)),16);R->TimerNotifyRegistered=1;
 S6Publish(50,EFI_NOT_READY);Status=S7pTimerInstallResident(T,mCpu,gBS,TimerFatal);R->TimerInstallStatus=Status;
 mTimerInstalled=T->Magic==S7P_TIMER_MAGIC;REQUIRE(!EFI_ERROR(Status)&&mTimerInstalled,17);
 mTimer=S7pTimerGetProtocol();REQUIRE(mTimer!=NULL,18);
 REQUIRE(!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period==0&&T->IrqEntries==0,19);
 REQUIRE(!EFI_ERROR(S7pTimerBeginPublication()),20);
 Status=gBS->InstallMultipleProtocolInterfaces(&mTimerHandle,&gEfiTimerArchProtocolGuid,mTimer,NULL);
 R->TimerPublicationStatus=Status;REQUIRE(!EFI_ERROR(Status),21);R->TimerPublished=1;
 REQUIRE(!EFI_ERROR(S7pTimerObservePublication()),22);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Found))&&Found==mTimer,23);R->TimerFound=1;
 REQUIRE(R->TimerNotifyCalls==1&&R->TimerNotifyMatched==1&&T->RegisterSuccess==1&&T->RegisterCalls==1,24);R->TimerRegistered=1;
 REQUIRE(!EFI_ERROR(mTimer->GetTimerPeriod(mTimer,&Period))&&Period==0&&T->IrqEntries==0,25);
 S6Publish(60,EFI_NOT_READY);
 REQUIRE(!EFI_ERROR(gBS->HandleProtocol(ImageHandle,&gEfiLoadedImageProtocolGuid,(VOID **)&mSelf))&&mSelf!=NULL&&
  PoolRange((UINTN)mSelf->ImageBase,mSelf->ImageSize),26);
 Status=LoadOwnedFile(&mRuntimeFile,EfiRuntimeServicesCode,EfiRuntimeServicesData,&RuntimeImage,&RuntimeLoaded);
 REQUIRE(!EFI_ERROR(Status),27);R->RuntimeImageHandle=(UINTN)RuntimeImage;
 R->RuntimeCodeBase=(UINTN)RuntimeLoaded->ImageBase;R->RuntimeCodeSize=RuntimeLoaded->ImageSize;R->RuntimeCodeType=RuntimeLoaded->ImageCodeType;
 Status=gBS->StartImage(RuntimeImage,NULL,NULL);R->RuntimeStartStatus=Status;REQUIRE(!EFI_ERROR(Status),28);
 REQUIRE(!EFI_ERROR(gBS->LocateProtocol(&gEfiRuntimeArchProtocolGuid,NULL,(VOID **)&mRuntime))&&mRuntime!=NULL&&!mRuntime->AtRuntime,29);R->RuntimeProtocol=(UINTN)mRuntime;
 Status=gBS->CalculateCrc32("123456789",9,&Crc);R->RuntimeCrcVector=Crc;REQUIRE(!EFI_ERROR(Status)&&Crc==0xCBF43926U,30);
 REQUIRE(TableCrc(&gBS->Hdr,sizeof(*gBS),&R->CrcBoot)&&TableCrc(&SystemTable->Hdr,sizeof(*SystemTable),&R->CrcSystem)&&
  TableCrc(&SystemTable->RuntimeServices->Hdr,sizeof(*SystemTable->RuntimeServices),&R->CrcRuntime),31);R->RuntimeReady=1;
 S6Publish(65,EFI_NOT_READY);
 Status=PrepareWindowsMedia(&MediaController);R->WindowsProbeStatus=Status;
 if(EFI_ERROR(Status)){Stop(Status,45);}
 S6Publish(73,EFI_NOT_READY);Status=PrepareBootCounter();R->MetronomeStatus=Status;REQUIRE(!EFI_ERROR(Status),32);
 S6Publish(74,EFI_NOT_READY);Status=PrepareBootConsole(Controller);REQUIRE(!EFI_ERROR(Status),33);
 S6Publish(75,EFI_NOT_READY);Status=PrepareVariables();R->VariablesInstallStatus=Status;REQUIRE(!EFI_ERROR(Status),36);
 REQUIRE(mSelf!=NULL&&ImageRange(mSelf,(UINTN)&mPsci,sizeof(mPsci))&&
  Stage6ReadDaif()==0x340&&S7pCpuCheckResident()&&S7pTimerCheckStopped(),37);
 S6Publish(76,EFI_NOT_READY);S6Text(0,"QUERYING NATIVE PSCI SERVICES",255,220,80);
 Status=PreparePsciEvidence();R->PsciQueryStatus=Status;REQUIRE(!EFI_ERROR(Status),38);
 S6Publish(77,EFI_NOT_READY);S6Text(0,"PUBLISHING DIAGNOSTIC ACPI ROOT",255,220,80);
 Status=PrepareAcpiDiscovery();REQUIRE(!EFI_ERROR(Status),39);
 REQUIRE(AcpiOwnershipValid(),40);
 REQUIRE(TableCrc(&gBS->Hdr,sizeof(*gBS),&R->CrcBoot)&&TableCrc(&SystemTable->Hdr,sizeof(*SystemTable),&R->CrcSystem)&&
  TableCrc(&SystemTable->RuntimeServices->Hdr,sizeof(*SystemTable->RuntimeServices),&R->CrcRuntime),34);
 REQUIRE(S7pCpuCheckResident()&&S7pTimerCheckStopped()&&T->FirstFailure==0&&C->FirstFailure==0,35);
 S6Publish(80,EFI_NOT_READY);Status=S7pWindowsStart(ImageHandle,MediaController,mTimer,S7P_WINDOWS_FILE_BYTES,S7P_WINDOWS_FILE_CRC32,S7P_WINDOWS_IMAGE_BYTES,EntryTerminal);
 R->WindowsProbeStatus=Status;
 if(mWindows->FirstFailure!=0||mWindows->State!=S7pEntryObserved||mWindows->StartReturned!=1){Stop(EFI_ERROR(Status)?Status:EFI_COMPROMISED_DATA,45);}
 EntryTerminal(mWindows,Status);return EFI_ABORTED;
}
