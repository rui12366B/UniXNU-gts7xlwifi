/** Resident services and real loader ExitBootServices handoff. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage6Common.h"
#include "S7pCpuArch.h"
#include "S7pTimerArch.h"
#include "../App/S7pExitBoot.h"
#include "S7pWindowsLoad.h"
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
STATIC S7P_LOAD_RECORD *mWindows=(VOID *)(UINTN)S7P_LOAD_RECORD_ADDRESS;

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
STATIC S7P_EBS_RECORD *mEbsRecord=(VOID *)(UINTN)S7P_EBS_RECORD_ADDRESS;
STATIC EFI_CPU_ARCH_PROTOCOL *mCpu;
STATIC EFI_TIMER_ARCH_PROTOCOL *mTimer;
STATIC EFI_RUNTIME_ARCH_PROTOCOL *mRuntime;
STATIC EFI_LOADED_IMAGE_PROTOCOL *mSelf;
STATIC EFI_HANDLE mParent,mCpuHandle,mTimerHandle;
STATIC EFI_EVENT mCpuNotify,mTimerNotify;
STATIC VOID *mCpuRegistration,*mTimerRegistration;
STATIC BOOLEAN mResidentInstalled,mPublicationStarted,mTimerInstalled;
STATIC S7P_EBS_HANDOFF mExitHandoff;
STATIC EFI_GUID mRuntimeFile={0xb601f8c4,0x43b7,0x4784,{0x95,0xb1,0xf4,0x22,0x6c,0xb4,0x0c,0xee}};
STATIC EFI_GUID mChildFile=S7P_EBS_CHILD_FILE_GUID;
STATIC EFI_GUID mPrivateGuid=S7P_EBS_HANDOFF_GUID;

STATIC BOOLEAN PoolRange(UINT64 Base,UINT64 Size)
{return Size!=0&&Base>=S7P_EBS_POOL_BASE&&Base<S7P_EBS_POOL_END&&Size<=S7P_EBS_POOL_END-Base;}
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
STATIC VOID Show(BOOLEAN Passed)
{
 S6_RECORD *R=S6Record();S7P_EBS_RECORD *E=mEbsRecord;S7P_LOAD_RECORD *W=mWindows;EFI_STATUS S;
 S=S6Text(0,Passed?"MICROSOFT ARM64 PE LOAD AND UNLOAD PASS":"MICROSOFT LOAD PROBE FAILED",Passed?64:255,Passed?255:80,Passed?96:64);
 if(!EFI_ERROR(S)){S=S6Pair(1,"WIN STATE",(UINT32)W->State,"CHECK FAIL",(UINT32)R->FailedCheck);}
 if(!EFI_ERROR(S)){S=S6Pair(2,"LOAD CALLS",(UINT32)W->LoadCalls,"UNLOAD",(UINT32)W->UnloadCalls);}
 if(!EFI_ERROR(S)){S=S6Pair(3,"START CALLS",(UINT32)W->StartCalls,"WIN FAIL",(UINT32)W->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(4,"FILE BYTES",(UINT32)W->FileBytes,"FILE CRC",(UINT32)W->FileCrc);}
 if(!EFI_ERROR(S)){S=S6Pair(5,"IMAGE BYTES",(UINT32)W->ImageSize,"DEFINED CRC",(UINT32)W->ImageDefinedCrc);}
 if(!EFI_ERROR(S)){S=S6Pair(6,"CODE TYPE",(UINT32)W->ImageCodeType,"DATA TYPE",(UINT32)W->ImageDataType);}
 if(!EFI_ERROR(S)){S=S6Pair(7,"MEDIA RO",(UINT32)R->WindowsMediaReadOnly,"BOUNDS",(UINT32)W->ImageBoundsPass);}
 if(!EFI_ERROR(S)){S=S6Pair(8,"EBS SUCCESS",(UINT32)E->EbsSucceeded,"ATTEMPTS",(UINT32)E->EbsAttempts);}
 if(!EFI_ERROR(S)){S=S6Pair(9,"BS ZERO",(UINT32)E->BootTableZero,"ST CLEAR",(UINT32)E->SystemCleared);}
 if(!EFI_ERROR(S)){S=S6Pair(10,"AT RUNTIME",(UINT32)E->RuntimeAfterExit,"APP FAIL",(UINT32)E->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Pair(11,"LATE IRQ",(UINT32)E->LateIrq,"LATE TICK",(UINT32)E->LateNotify);}
 if(!EFI_ERROR(S)){S=S6Pair(12,"PARENT QUIET",(UINT32)E->ParentTimerQuiet,"CPU MASKED",(UINT32)E->ParentCpuMasked);}
 if(!EFI_ERROR(S)){S=S6Pair(13,"GATES",(UINT32)R->ControllerGateFlags,"TERM STOP",(UINT32)R->TerminalStopped);}
 if(!EFI_ERROR(S)){S=S6Pair(14,"WIN FLAGS",(UINT32)W->Flags,"TMR FLAGS",(UINT32)mTimerRecord->Flags);}
 if(!EFI_ERROR(S)){S=S6Pair(15,"FINAL DAIF",(UINT32)R->DaifFinal,"NESTED",(UINT32)mCpuRecord->NestedEntries);}
 if(!EFI_ERROR(S)){S=S6Pair(16,"WIN STATUS",(UINT32)(W->Magic==S7P_LOAD_MAGIC?W->FinalStatus:R->WindowsProbeStatus),"EBS STATE",(UINT32)E->State);}
 if(!EFI_ERROR(S)){S=S6Pair(17,"CHILD FLAGS",(UINT32)E->Flags,"PARENT",(UINT32)E->ParentFinalFlags);}
 if(!EFI_ERROR(S)){S=S6Pair(18,"STAGE",(UINT32)R->Stage,"CPU FAIL",(UINT32)mCpuRecord->FirstFailure);}
 if(!EFI_ERROR(S)){S=S6Text(19,"ENTRY NOT EXECUTED - NO WINDOWS BOOT",80,220,255);}R->DisplayStatus=S;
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

STATIC NORETURN VOID EFIAPI ChildTerminal(S7P_EBS_RECORD *E,EFI_STATUS Status)
{
 S6_RECORD *R=S6Record();BOOLEAN TimerSafe,CpuSafe;
 R->EbsChildStatus=Status;R->AfterExitCounter=Stage6ReadCounter();
 if(E!=mEbsRecord){Stop(EFI_COMPROMISED_DATA,38);}
 R->ChildEntered=E->Magic==S7P_EBS_MAGIC;R->EbsSuccess=E->EbsSucceeded;R->EbsFailure=E->FirstFailure;
 if(EFI_ERROR(Status)){Stop(Status,38);}
 REQUIRE(E->Magic==S7P_EBS_MAGIC&&E->Version==1&&E->Size==sizeof(*E)&&E->State==S7pEbsPost&&
  R->WindowsLoadPassed==1&&mWindows->State==S7pLoadPassed&&mWindows->StartCalls==0&&
  E->FirstFailure==0&&E->FinalStatus==EFI_SUCCESS&&E->Flags==S7P_EBS_EVIDENCE_FLAGS_ALL&&
  E->EbsSucceeded==1&&E->RuntimeAfterExit==1&&E->BootTableZero==1&&E->SystemCleared==1&&
  E->ChildHandle==(UINTN)mExitHandoff.ChildImageHandle&&E->ParentHandle==(UINTN)mParent&&
  E->SystemTable==(UINTN)mExitHandoff.SystemTable&&E->RuntimeArch==(UINTN)mRuntime,38);
 // Prove the real Core already stopped its timer before private cleanup can
 // change anything. This is a direct read, not the live protocol method.
 REQUIRE(mTimerRecord->State==S7pTimerStopped&&mTimerRecord->EffectivePeriod==0&&
  mTimerRecord->FirstFailure==0&&mTimerRecord->StopCalls==E->TimerStopAfter&&
  mTimerRecord->StopSuccess==E->TimerStopSuccessAfter&&
  mCpuRecord->State==S7pCpuPublished&&Stage6ReadDaif()==0x3C0&&
  FreshGateFlags()==31&&Stage6ReadTimerCval()==mTimerRecord->InitialCval,44);
 E->ParentTerminalEntered=1;
 TimerSafe=S7pTimerTerminalStop(0);R->TimerTerminal=TimerSafe;E->ParentTimerQuiet=TimerSafe;
 CpuSafe=S7pCpuTerminalStop(0);R->TerminalStopped=CpuSafe;E->ParentCpuMasked=CpuSafe;
 E->ParentFinalFlags=1|(TimerSafe?2:0)|(CpuSafe?4:0);
 REQUIRE(TimerSafe,39);REQUIRE(CpuSafe,40);
 R->VbarFinal=Stage6ReadVbar();R->DaifFinal=Stage6ReadDaif();R->ControllerGateFlags=FreshGateFlags();
 REQUIRE(S7pCpuCheckResident()&&S7pTimerCheckStopped()&&mRuntime->AtRuntime&&
  mCpuRecord->FirstFailure==0&&mTimerRecord->FirstFailure==0&&R->DaifFinal==0x3C0&&
  R->VbarFinal==mCpuRecord->ResidentVbar,41);
 REQUIRE(R->ControllerGateFlags==31,42);
 REQUIRE(mCpuRecord->NestedEntries==0&&mCpuRecord->UnexpectedEntries==0&&mCpuRecord->MemoryCalls==0&&
  mTimerRecord->IrqEntries>=2&&mTimerRecord->IrqEntries==mTimerRecord->IarReads&&
  mTimerRecord->IarReads==mTimerRecord->EoiWrites&&mTimerRecord->EoiWrites==mTimerRecord->NotifyCalls&&mTimerRecord->DirWrites==0,43);
 E->ParentFinalFlags|=8;E->State=S7pEbsTerminal;E->FinalStatus=EFI_SUCCESS;
 R->EndCounter=Stage6ReadCounter();S6Publish(100,EFI_SUCCESS);Show(TRUE);CpuDeadLoop();UNREACHABLE();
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
EFI_STATUS EFIAPI Stage6RunnerEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *SystemTable)
{
 S6_RECORD *R=S6Record();S7P_CPU_RECORD *C=mCpuRecord;S7P_TIMER_RECORD *T=mTimerRecord;
 S7P_IRQ_EVIDENCE *P=(VOID *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;EFI_STATUS Status;
 EFI_HANDLE Controller,RuntimeImage,Child,MediaController;EFI_LOADED_IMAGE_PROTOCOL *RuntimeLoaded,*ChildLoaded;
 VOID *Found=NULL;BOOLEAN Irq=FALSE;UINT64 Period;UINT32 Crc=0;
 ZeroMem(R,sizeof(*R));ZeroMem(C,sizeof(*C));ZeroMem(T,sizeof(*T));ZeroMem(mEbsRecord,sizeof(*mEbsRecord));ZeroMem(mWindows,sizeof(*mWindows));
 R->Version=1;R->Size=sizeof(*R);R->RunnerHandle=(UINTN)ImageHandle;R->CoreRaiseTplAddress=(UINTN)gBS->RaiseTPL;
 R->ActualEbsPointer=(UINTN)gBS->ExitBootServices;R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
 R->CpuAddress=S7P_CPU_ADDRESS;R->CpuSize=sizeof(*C);R->PrepAddress=S7P_IRQ_EVIDENCE_ADDRESS;R->PrepOutcome=MAX_UINT64;
 R->WindowsAddress=S7P_LOAD_RECORD_ADDRESS;R->WindowsSize=sizeof(*mWindows);
 R->TimerAddress=S7P_TIMER_ADDRESS;R->TimerSize=sizeof(*T);R->ChildRecordAddress=S7P_EBS_RECORD_ADDRESS;R->ChildRecordSize=sizeof(*mEbsRecord);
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
 S6Publish(72,EFI_NOT_READY);Status=S7pWindowsLoadOnly(ImageHandle,MediaController,mTimer,S7P_WINDOWS_FILE_BYTES,S7P_WINDOWS_FILE_CRC32,S7P_WINDOWS_IMAGE_BYTES);
 R->WindowsProbeStatus=Status;
 REQUIRE(!EFI_ERROR(Status)&&mWindows->State==S7pLoadPassed&&mWindows->Flags==S7P_LOAD_FLAGS_ALL&&
  mWindows->FirstFailure==0&&mWindows->StartCalls==0&&mWindows->LoadCalls==1&&mWindows->UnloadCalls==1,45);R->WindowsLoadPassed=1;
 Status=LoadOwnedFile(&mChildFile,EfiLoaderCode,EfiLoaderData,&Child,&ChildLoaded);R->ChildLoadStatus=Status;
 REQUIRE(!EFI_ERROR(Status),32);R->ChildImageHandle=(UINTN)Child;R->ChildCodeBase=(UINTN)ChildLoaded->ImageBase;
 R->ChildCodeSize=ChildLoaded->ImageSize;R->ChildDataType=ChildLoaded->ImageDataType;
 REQUIRE((UINTN)ChildLoaded->ImageBase<=((UINTN)ChildLoaded->ImageBase+ChildLoaded->ImageSize)&&C->SyncEntries==3&&
  C->ContextProbePassed==1&&T->GuardBrkPassed==1&&T->GuardAbortPassed==1,33);
 ZeroMem(&mExitHandoff,sizeof(mExitHandoff));mExitHandoff.Magic=S7P_EBS_HANDOFF_MAGIC;mExitHandoff.Version=1;mExitHandoff.Size=sizeof(mExitHandoff);
 mExitHandoff.ParentImageHandle=mParent;mExitHandoff.ChildImageHandle=Child;mExitHandoff.SystemTable=SystemTable;
 mExitHandoff.RuntimeArch=mRuntime;mExitHandoff.Timer=mTimer;mExitHandoff.Cpu=mCpu;mExitHandoff.Record=mEbsRecord;
 mExitHandoff.ParentImageBase=(UINTN)mSelf->ImageBase;mExitHandoff.ParentImageSize=mSelf->ImageSize;
 mExitHandoff.ChildImageBase=(UINTN)ChildLoaded->ImageBase;mExitHandoff.ChildImageSize=ChildLoaded->ImageSize;
 mExitHandoff.RuntimeDriverBase=R->RuntimeCodeBase;mExitHandoff.RuntimeDriverSize=R->RuntimeCodeSize;
 mExitHandoff.Frequency=R->Frequency;mExitHandoff.FramebufferBase=S6_FB_ADDRESS;mExitHandoff.FramebufferBytes=S6_FB_BYTES;
 mExitHandoff.FramebufferWidth=S6_WIDTH;mExitHandoff.FramebufferHeight=S6_HEIGHT;mExitHandoff.FramebufferStride=S6_WIDTH*4;
 mExitHandoff.CpuDisableCalls=&C->DisableCalls;mExitHandoff.TimerSetCalls=&T->SetCalls;mExitHandoff.TimerStopCalls=&T->StopCalls;
 mExitHandoff.TimerStopSuccess=&T->StopSuccess;mExitHandoff.IrqEntries=&T->IrqEntries;mExitHandoff.NotifyCalls=&T->NotifyCalls;
 mExitHandoff.TimerEffectivePeriod=&T->EffectivePeriod;mExitHandoff.Terminal=ChildTerminal;
 mExitHandoff.Crc32=LocalCrc(&mExitHandoff,sizeof(mExitHandoff),OFFSET_OF(S7P_EBS_HANDOFF,Crc32),sizeof(mExitHandoff.Crc32));
 R->HandoffAddress=(UINTN)&mExitHandoff;
 REQUIRE(PoolRange((UINTN)&mExitHandoff,sizeof(mExitHandoff))&&
  (UINTN)ChildTerminal>=mExitHandoff.ParentImageBase&&(UINTN)ChildTerminal-mExitHandoff.ParentImageBase<mExitHandoff.ParentImageSize,34);
 REQUIRE(!EFI_ERROR(gBS->InstallMultipleProtocolInterfaces(&mParent,&mPrivateGuid,&mExitHandoff,NULL)),35);R->HandoffInstalled=1;
 REQUIRE(S7pCpuCheckResident()&&S7pTimerCheckStopped()&&T->FirstFailure==0&&C->FirstFailure==0,36);
 R->BeforeExitCounter=Stage6ReadCounter();R->ChildStartStatus=EFI_NOT_READY;S6Publish(75,EFI_NOT_READY);
 Status=gBS->StartImage(Child,NULL,NULL);R->ChildStartStatus=Status;
 // The child must never return through CoreStartImage after EBS or a failed attempt.
 Stop(EFI_ERROR(Status)?Status:EFI_ABORTED,37);return EFI_ABORTED;
}

