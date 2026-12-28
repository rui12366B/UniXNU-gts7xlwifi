/** Isolated runtime-resident pre-EBS read bridge, deliberately no VariableArch.
  The parent entry probe must retain its NORETURN BeforeEBS boundary stop.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pBootstrapVariables.h"
#include <Protocol/LoadedImage.h>
#include <Protocol/Variable.h>
#include <Protocol/VariableWrite.h>
#include <Guid/EventGroup.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#define NOINLINE __attribute__((noinline))
#define CALLER ((UINTN)__builtin_return_address(0))
STATIC EFI_GUID mPrivateGuid=S7P_VAR_PRIVATE_GUID;
STATIC S7P_VAR_RECORD mRecord;
STATIC S7P_VAR_PRIVATE mPrivate={1,sizeof(S7P_VAR_PRIVATE),&mRecord};
STATIC BOOLEAN mReady;
STATIC VOID Publish(VOID){MemoryFence();WriteBackDataCacheRange(&mRecord,sizeof(mRecord));}
STATIC BOOLEAN Owned(UINT64 A,UINT64 N){return N!=0&&A>=0xC0000000ULL&&A<0xCDFC0000ULL&&N<=0xCDFC0000ULL-A;}
STATIC VOID Begin(UINTN Op,UINTN Caller,CHAR16 *Name,EFI_GUID *Guid,UINT64 Input,UINT64 Attributes){
 S7P_VAR_CALL *C=&mRecord.Calls[mRecord.CallCount%16];
 ZeroMem(C,sizeof(*C));C->Sequence=mRecord.CallCount+1;C->Operation=Op;C->CallerPc=Caller;
 C->InputBytes=Input;C->Attributes=Attributes;
 // Keep pointer values for a bounded external trace, but do not pre-read
 // buffers that the real API may reject without accessing them.
 C->NameAddress=(UINTN)Name;C->GuidAddress=(UINTN)Guid;
 mRecord.LastCaller[Op-1]=Caller;
 if(Op==1)mRecord.GetCalls++;else if(Op==2)mRecord.NextCalls++;
 else if(Op==3)mRecord.SetCalls++;else mRecord.QueryCalls++;
}
STATIC EFI_STATUS End(EFI_STATUS S,UINT64 Output,UINT64 Attributes,UINT64 Value){
 S7P_VAR_CALL *C=&mRecord.Calls[mRecord.CallCount%16];C->Status=S;C->OutputBytes=Output;
 C->Attributes=Attributes;C->Value=Value;mRecord.CallCount++;Publish();return S;
}
STATIC VOID Known(CHAR16 *Name,EFI_GUID *Guid){
 S7P_VAR_CALL *C=&mRecord.Calls[mRecord.CallCount%16];
 S7pVarDescribeKnown(Name,Guid,C->Name,&C->Guid);
}
STATIC NOINLINE EFI_STATUS EFIAPI Read(CHAR16 *Name,EFI_GUID *Guid,UINT32 *Attributes,UINTN *Bytes,VOID *Data){
 UINTN Pc=CALLER;EFI_STATUS S;UINT64 A=0,V=0,Out=0;
 if(!mReady)return EFI_UNSUPPORTED;
 S=S7pVarRead(Name,Guid,Attributes,Bytes,Data);
 Begin(1,Pc,Name,Guid,0,0);
 if(S==EFI_SUCCESS||S==EFI_BUFFER_TOO_SMALL){
  Out=*Bytes;if(Attributes!=NULL)A=*Attributes;Known(Name,Guid);
 }
 if(S==EFI_SUCCESS)V=*(UINT8 *)Data;
 return End(S,Out,A,V);
}
STATIC NOINLINE EFI_STATUS EFIAPI Next(UINTN *Bytes,CHAR16 *Name,EFI_GUID *Guid){
 UINTN Pc=CALLER;EFI_STATUS S;UINT64 Out=0;
 if(!mReady)return EFI_UNSUPPORTED;
 S=S7pVarNext(Bytes,Name,Guid);Begin(2,Pc,Name,Guid,0,0);
 if(S==EFI_SUCCESS||S==EFI_BUFFER_TOO_SMALL)Out=*Bytes;
 if(S==EFI_SUCCESS)Known(Name,Guid);
 return End(S,Out,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Set(CHAR16 *Name,EFI_GUID *Guid,UINT32 Attributes,UINTN Bytes,VOID *Data){
 UINTN Pc=CALLER;EFI_STATUS S;
 if(!mReady)return EFI_UNSUPPORTED;
 S=S7pVarSet(Name,Guid,Attributes,Bytes,Data);Begin(3,Pc,Name,Guid,Bytes,Attributes);
 if(S==EFI_WRITE_PROTECTED)Known(Name,Guid);
 // No path returns write success, performs Samsung persistence or claims auth.
 return End(S,0,Attributes,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Query(UINT32 Attributes,UINT64 *Max,UINT64 *Remaining,UINT64 *MaxVariable){
 UINTN Pc=CALLER;EFI_STATUS S;
 if(!mReady)return EFI_UNSUPPORTED;
 S=S7pVarQuery(Attributes,Max,Remaining,MaxVariable);Begin(4,Pc,NULL,NULL,0,Attributes);
 return End(S,0,Attributes,0);
}
STATIC VOID EFIAPI BeforeEbs(EFI_EVENT Event,VOID *Context){
 (VOID)Event;(VOID)Context;mReady=FALSE;mRecord.BeforeEbsEvents++;mRecord.State=3;Publish();
 // No Boot Service is invoked here. The independent parent NORETURN callback
 // stops the diagnostic before Core can terminate services at valid TPL.
}
EFI_STATUS EFIAPI S7pBootstrapVariablesEntry(EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *St){
 EFI_STATUS S;EFI_LOADED_IMAGE_PROTOCOL *Li=NULL;EFI_RUNTIME_SERVICES NextRt;
 EFI_HANDLE Handle=NULL;EFI_EVENT Event=NULL;UINT32 Crc;VOID *Existing=NULL;
 if(mReady||mRecord.State!=0)return EFI_ALREADY_STARTED;
 if(St==NULL||!Owned((UINTN)St,sizeof(*St))||St->BootServices!=gBS||
 !Owned((UINTN)St->RuntimeServices,sizeof(*St->RuntimeServices)))return EFI_INVALID_PARAMETER;
 S=gBS->LocateProtocol(&gEfiVariableArchProtocolGuid,NULL,&Existing);
 if(S!=EFI_NOT_FOUND)return EFI_ALREADY_STARTED;
 S=gBS->LocateProtocol(&gEfiVariableWriteArchProtocolGuid,NULL,&Existing);
 if(S!=EFI_NOT_FOUND)return EFI_ALREADY_STARTED;
 S=gBS->LocateProtocol(&mPrivateGuid,NULL,&Existing);
 if(S!=EFI_NOT_FOUND)return EFI_ALREADY_STARTED;
 S=gBS->HandleProtocol(ImageHandle,&gEfiLoadedImageProtocolGuid,(VOID **)&Li);
 if(EFI_ERROR(S)||!Owned((UINTN)Li,sizeof(*Li))||!Owned((UINTN)Li->ImageBase,Li->ImageSize)||
 ((UINTN)Li->ImageBase&65535)!=0||Li->ImageCodeType!=EfiRuntimeServicesCode||Li->ImageDataType!=EfiRuntimeServicesData||
 (UINTN)&mRecord<(UINTN)Li->ImageBase||(UINTN)&mRecord-(UINTN)Li->ImageBase>Li->ImageSize||
 sizeof(mRecord)>Li->ImageSize-((UINTN)&mRecord-(UINTN)Li->ImageBase))return EFI_COMPROMISED_DATA;
 ZeroMem(&mRecord,sizeof(mRecord));mRecord.Magic=S7P_VAR_MAGIC;mRecord.Version=1;mRecord.Size=sizeof(mRecord);mRecord.State=1;
 mRecord.ImageHandle=(UINTN)ImageHandle;mRecord.ImageBase=(UINTN)Li->ImageBase;mRecord.ImageSize=Li->ImageSize;
 mRecord.ImageCodeType=Li->ImageCodeType;mRecord.ImageDataType=Li->ImageDataType;mRecord.RuntimeTable=(UINTN)St->RuntimeServices;
 mRecord.PreviousGet=(UINTN)St->RuntimeServices->GetVariable;mRecord.PreviousNext=(UINTN)St->RuntimeServices->GetNextVariableName;
 mRecord.PreviousSet=(UINTN)St->RuntimeServices->SetVariable;mRecord.PreviousQuery=(UINTN)St->RuntimeServices->QueryVariableInfo;
 mRecord.GetPointer=(UINTN)Read;mRecord.NextPointer=(UINTN)Next;mRecord.SetPointer=(UINTN)Set;mRecord.QueryPointer=(UINTN)Query;
 if(St->RuntimeServices->Hdr.Signature!=EFI_RUNTIME_SERVICES_SIGNATURE||St->RuntimeServices->Hdr.HeaderSize!=sizeof(NextRt)){
  S=EFI_COMPROMISED_DATA;goto Failed;}
 CopyMem(&NextRt,St->RuntimeServices,sizeof(NextRt));NextRt.Hdr.CRC32=0;
 S=gBS->CalculateCrc32(&NextRt,sizeof(NextRt),&Crc);
 if(EFI_ERROR(S)||Crc!=St->RuntimeServices->Hdr.CRC32){S=EFI_CRC_ERROR;goto Failed;}
 NextRt.GetVariable=Read;NextRt.GetNextVariableName=Next;NextRt.SetVariable=Set;NextRt.QueryVariableInfo=Query;
 NextRt.Hdr.CRC32=0;S=gBS->CalculateCrc32(&NextRt,sizeof(NextRt),&Crc);if(EFI_ERROR(S))goto Failed;
 NextRt.Hdr.CRC32=Crc;
 S=gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_NOTIFY,BeforeEbs,NULL,&gEfiEventBeforeExitBootServicesGuid,&Event);
 if(EFI_ERROR(S))goto Failed;
 // A private ready marker says only what this source implements. Neither
 // EFI_VARIABLE_ARCH_PROTOCOL nor EFI_VARIABLE_WRITE_ARCH_PROTOCOL is installed.
 S=gBS->InstallMultipleProtocolInterfaces(&Handle,&mPrivateGuid,&mPrivate,NULL);
 if(EFI_ERROR(S))goto Failed;
 CopyMem(St->RuntimeServices,&NextRt,sizeof(NextRt));WriteBackDataCacheRange(St->RuntimeServices,sizeof(NextRt));MemoryFence();
 mRecord.PrivateHandle=(UINTN)Handle;mRecord.RuntimeTableCrc=Crc;mRecord.Installed=1;mRecord.InstallStatus=EFI_SUCCESS;
 mReady=TRUE;mRecord.State=2;Publish();return EFI_SUCCESS;
Failed:
 if(Event!=NULL){
  EFI_STATUS Cleanup=gBS->CloseEvent(Event);mRecord.CleanupStatus=Cleanup;
  // A failed close leaves a callback into this module. Never return an error
  // to CoreStartImage (which would unload it) while that callback remains live.
  if(EFI_ERROR(Cleanup)){
   mRecord.InstallStatus=S;mRecord.State=255;Publish();CpuDeadLoop();UNREACHABLE();
  }
 }
 mRecord.InstallStatus=S;mRecord.State=255;Publish();return S;
}
