/** Real Core filesystem LoadImage/UnloadImage probe. No Microsoft entry call.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pWindowsLoad.h"
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Guid/FileInfo.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DevicePathLib.h>
#include <Library/BaseMemoryLib.h>

STATIC CONST CHAR16 mPath[]=S7P_LOAD_PATH;
STATIC S7P_LOAD_RECORD *Record(VOID){return (VOID *)(UINTN)S7P_LOAD_RECORD_ADDRESS;}
STATIC VOID Mark(UINTN Bit){Record()->Flags|=1ULL<<Bit;}
STATIC EFI_STATUS Failed(UINTN Why,EFI_STATUS S){S7P_LOAD_RECORD *R=Record();
 if(R->FirstFailure==0){R->FirstFailure=Why;R->FailedAt=R->State;}
 R->State=S7pLoadFailed;R->FinalStatus=S;return S;}
STATIC UINT16 NodeLength(CONST UINT8 *P){return (UINT16)(P[2]|((UINT16)P[3]<<8));}
STATIC UINTN PathLength(CONST EFI_DEVICE_PATH_PROTOCOL *Path){
 CONST UINT8 *B=(CONST VOID *)Path;UINTN N=0,L,I;
 for(I=0;I<32;I++){
  if(N>512-4||!S7pLoadOwned((UINTN)B+N,4))return 0;
  L=NodeLength(B+N);
  if(L<4||L>512-N||!S7pLoadOwned((UINTN)B+N,L))return 0;
  if(B[N]==0x7F)return B[N+1]==0xFF&&L==4?N+4:0;
  N+=L;
 }return 0;
}
STATIC BOOLEAN FilePathValid(CONST EFI_DEVICE_PATH_PROTOCOL *Path){
 CONST UINT8 *B=(CONST VOID *)Path;UINTN N=sizeof(mPath)+8;
 return S7pLoadOwned((UINTN)B,N)&&PathLength(Path)==N&&B[0]==4&&B[1]==4&&
 NodeLength(B)==sizeof(mPath)+4&&CompareMem(B+4,mPath,sizeof(mPath))==0&&
 B[N-4]==0x7F&&B[N-3]==0xFF&&NodeLength(B+N-4)==4;
}
STATIC BOOLEAN Guard(CONST UINT8 *P){UINTN I;for(I=0;I<128;I++)if(P[I]!=0xA7)return FALSE;return TRUE;}
STATIC EFI_STATUS Capture(UINTN Slot){
 S7P_LOAD_RECORD *R=Record();S7P_LOAD_MAP *M=&R->Maps[Slot];EFI_STATUS S;
 UINTN Need=0,Key=0,Stride=0,Capacity,Actual;UINT32 V=0,Crc=0;UINT8 *Raw=NULL,*Map;
 SetMem(M,sizeof(*M),0);R->MapCalls++;S=gBS->GetMemoryMap(&Need,NULL,&Key,&Stride,&V);
 M->ProbeStatus=S;M->Required=Need;
 if(S!=EFI_BUFFER_TOO_SMALL||Need==0||Need>S7P_LOAD_MAP_MAX-8192){M->Status=S;return EFI_COMPROMISED_DATA;}
 Capacity=(Need+8192+4095)&~(UINTN)4095;
 if(Capacity>S7P_LOAD_MAP_MAX){M->Status=EFI_OUT_OF_RESOURCES;return EFI_OUT_OF_RESOURCES;}
 S=gBS->AllocatePool(EfiBootServicesData,Capacity+256,(VOID **)&Raw);
 if(EFI_ERROR(S)){M->Status=S;return S;}
 M->AllocationAddress=(UINTN)Raw;M->AllocationBytes=Capacity+256;M->BufferBytes=Capacity;
 if(!S7pLoadOwned((UINTN)Raw,Capacity+256)){M->Status=EFI_COMPROMISED_DATA;return EFI_COMPROMISED_DATA;}
 SetMem(Raw,128,0xA7);Map=Raw+128;SetMem(Map+Capacity,128,0xA7);
 Actual=Capacity;S=gBS->GetMemoryMap(&Actual,(VOID *)Map,&Key,&Stride,&V);
 M->Status=S;M->Actual=Actual;M->Key=Key;M->Stride=Stride;M->Version=V;
 if(!EFI_ERROR(S)&&(Actual==0||Actual>Capacity))S=EFI_COMPROMISED_DATA;
 if(!EFI_ERROR(S)&&!S7pLoadMapValidate(M,Map,Actual,Stride,V))S=EFI_COMPROMISED_DATA;
 if(!EFI_ERROR(S)){S=gBS->CalculateCrc32(Map,Actual,&Crc);M->Crc=Crc;}
 if(!Guard(Raw)||!Guard(Map+Capacity)){R->MapGuardFailures++;S=EFI_COMPROMISED_DATA;}
 // Retain all three owned buffers through EBS/terminal. The harness captures
 // the complete original map using AllocationAddress+128 and Actual bytes.
 // MapFreeFailures remains zero because no map FreePool is attempted.
 if(!EFI_ERROR(S))M->Complete=1;else M->Status=S;
 return S;
}

EFI_STATUS EFIAPI S7pWindowsLoadOnly(EFI_HANDLE Parent,EFI_HANDLE Media,
 EFI_TIMER_ARCH_PROTOCOL *Timer,UINT64 ExpectedBytes,UINT32 ExpectedCrc,UINT64 ExpectedImage){
 S7P_LOAD_RECORD *R=Record();EFI_STATUS S=EFI_SUCCESS,F;
 EFI_LOADED_IMAGE_PROTOCOL *Self=NULL,*Li=NULL;EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;
 EFI_BLOCK_IO_PROTOCOL *Bio=NULL;EFI_DEVICE_PATH_PROTOCOL *MediaPath=NULL,*Path=NULL;
 EFI_FILE_PROTOCOL *Volume=NULL,*File=NULL;EFI_FILE_INFO *Info=NULL;VOID *Buffer=NULL,*Gone=NULL;
 EFI_HANDLE Image=NULL;UINTN N,InfoBytes=0,FileBytes=0;UINT64 Period=MAX_UINT64,Entry=0,Alignment=0;
 EFI_IMAGE_LOAD LoadImage=NULL;EFI_IMAGE_UNLOAD UnloadImage=NULL;
 UINT32 Crc=0;BOOLEAN Loaded=FALSE;
 SetMem(R,sizeof(*R),0);
 R->Magic=S7P_LOAD_MAGIC;R->Version=1;R->Size=sizeof(*R);R->State=S7pLoadEntry;
 R->ParentHandle=(UINTN)Parent;R->MediaController=(UINTN)Media;R->BootServices=(UINTN)gBS;
 R->TimerProtocol=(UINTN)Timer;R->ExpectedBytes=ExpectedBytes;R->ExpectedCrc=ExpectedCrc;R->ExpectedSizeOfImage=ExpectedImage;
 if(Parent==NULL||Media==NULL||Parent==Media||ExpectedBytes==0||ExpectedBytes>8304640||
 ExpectedImage==0||ExpectedImage>S7P_LOAD_POOL_END-S7P_LOAD_POOL_BASE||
 !S7pLoadOwned((UINTN)gBS,sizeof(*gBS))||gBS->LoadImage==NULL||gBS->UnloadImage==NULL||
 !S7pLoadOwned((UINTN)Timer,sizeof(*Timer))||Timer->GetTimerPeriod==NULL){S=Failed(1,EFI_INVALID_PARAMETER);goto Cleanup;}
 LoadImage=gBS->LoadImage;UnloadImage=gBS->UnloadImage;
 R->ActualLoadImage=(UINTN)LoadImage;R->ActualUnloadImage=(UINTN)UnloadImage;
 S=gBS->HandleProtocol(Parent,&gEfiLoadedImageProtocolGuid,(VOID **)&Self);R->ParentProtocolStatus=S;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)Self,sizeof(*Self))||!S7pLoadOwned((UINTN)Self->ImageBase,Self->ImageSize)){S=Failed(2,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->ParentImageBase=(UINTN)Self->ImageBase;R->ParentImageSize=Self->ImageSize;Mark(0);
 S=gBS->HandleProtocol(Media,&gEfiDevicePathProtocolGuid,(VOID **)&MediaPath);R->MediaPathStatus=S;
 N=EFI_ERROR(S)?0:PathLength(MediaPath);R->MediaPathBytes=N;
 if(N==0){S=Failed(3,EFI_COMPROMISED_DATA);goto Cleanup;}
 S=gBS->CalculateCrc32(MediaPath,N,&Crc);R->MediaPathCrc=Crc;if(EFI_ERROR(S)){S=Failed(4,S);goto Cleanup;}
 S=gBS->HandleProtocol(Media,&gEfiBlockIoProtocolGuid,(VOID **)&Bio);
 R->BlockIoProtocol=(UINTN)Bio;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)Bio,sizeof(*Bio))||!S7pLoadOwned((UINTN)Bio->Media,sizeof(*Bio->Media))||
 !Bio->Media->ReadOnly||!Bio->Media->MediaPresent||Bio->Media->BlockSize!=512){S=Failed(5,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(1);
 S=gBS->HandleProtocol(Media,&gEfiSimpleFileSystemProtocolGuid,(VOID **)&Fs);R->FilesystemStatus=S;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)Fs,sizeof(*Fs))||Fs->OpenVolume==NULL){S=Failed(6,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(2);
 S=Fs->OpenVolume(Fs,&Volume);R->OpenVolumeStatus=S;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)Volume,sizeof(*Volume))){S=Failed(7,EFI_COMPROMISED_DATA);goto Cleanup;}
 S=Volume->Open(Volume,&File,(CHAR16 *)mPath,EFI_FILE_MODE_READ,0);R->FileOpenStatus=S;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)File,sizeof(*File))){S=Failed(8,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(3);R->State=S7pLoadMedia;
 S=File->GetInfo(File,&gEfiFileInfoGuid,&InfoBytes,NULL);R->FileInfoStatus=S;
 if(S!=EFI_BUFFER_TOO_SMALL||InfoBytes<sizeof(EFI_FILE_INFO)||InfoBytes>4096){S=Failed(9,EFI_COMPROMISED_DATA);goto Cleanup;}
 S=gBS->AllocatePool(EfiBootServicesData,InfoBytes,(VOID **)&Info);R->FileInfoAllocation=(UINTN)Info;
 if(EFI_ERROR(S)){S=Failed(10,S);goto Cleanup;}
 if(!S7pLoadOwned((UINTN)Info,InfoBytes)){Info=NULL;S=Failed(11,EFI_COMPROMISED_DATA);goto Cleanup;}
 N=InfoBytes;S=File->GetInfo(File,&gEfiFileInfoGuid,&N,Info);R->FileInfoStatus=S;
 if(EFI_ERROR(S)||N>InfoBytes||N<sizeof(EFI_FILE_INFO)||Info->Size>N||Info->Size<sizeof(EFI_FILE_INFO)||
 Info->FileSize!=ExpectedBytes||(Info->Attribute&EFI_FILE_DIRECTORY)!=0){S=Failed(12,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->FileBytes=Info->FileSize;R->FileAttributes=Info->Attribute;Mark(4);
 S=gBS->FreePool(Info);R->FileInfoFreeStatus=S;Info=NULL;if(EFI_ERROR(S)){S=Failed(13,S);goto Cleanup;}
 S=gBS->AllocatePool(EfiBootServicesData,(UINTN)ExpectedBytes,&Buffer);
 if(EFI_ERROR(S)){S=Failed(14,S);goto Cleanup;}R->FileBufferAddress=(UINTN)Buffer;R->FileBufferBytes=ExpectedBytes;
 if(!S7pLoadOwned((UINTN)Buffer,ExpectedBytes)){Buffer=NULL;S=Failed(15,EFI_COMPROMISED_DATA);goto Cleanup;}
 FileBytes=(UINTN)ExpectedBytes;S=File->Read(File,&FileBytes,Buffer);R->FileReadStatus=S;R->FileReadBytes=FileBytes;
 if(EFI_ERROR(S)||FileBytes!=ExpectedBytes){S=Failed(16,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(5);
 S=gBS->CalculateCrc32(Buffer,FileBytes,&Crc);R->FileCrcStatus=S;R->FileCrc=Crc;
 if(EFI_ERROR(S)||Crc!=ExpectedCrc){S=Failed(17,EFI_CRC_ERROR);goto Cleanup;}Mark(6);
 if(!S7pLoadPeValidate(Buffer,FileBytes,ExpectedImage,&Entry,&Alignment)){S=Failed(18,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->ExpectedPeEntryRva=Entry;R->ExpectedPeAlignment=Alignment;
 S=File->Close(File);R->FileCloseStatus=S;File=NULL;if(EFI_ERROR(S)){S=Failed(20,S);goto Cleanup;}
 S=Volume->Close(Volume);R->VolumeCloseStatus=S;Volume=NULL;if(EFI_ERROR(S)){S=Failed(21,S);goto Cleanup;}Mark(7);R->State=S7pLoadFile;
 S=Timer->GetTimerPeriod(Timer,&Period);R->TimerBeforeStatus=S;R->TimerBeforePeriod=Period;
 if(EFI_ERROR(S)||Period!=0){S=Failed(22,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(8);
 Path=FileDevicePath(Media,(CHAR16 *)mPath);R->PathAddress=(UINTN)Path;
 if(Path==NULL||PathLength(Path)==0){S=Failed(23,EFI_COMPROMISED_DATA);goto Cleanup;}
 S=Capture(1);if(EFI_ERROR(S)){S=Failed(24,S);goto Cleanup;}Mark(9);R->State=S7pLoadBefore;
 R->LoadCalls++;S=LoadImage(FALSE,Parent,Path,NULL,0,&Image);R->LoadStatus=S;R->LoadedHandle=(UINTN)Image;
 if(Image!=NULL)Loaded=TRUE;
 if(EFI_ERROR(S)||Image==NULL){S=Failed(25,EFI_ERROR(S)?S:EFI_COMPROMISED_DATA);goto Cleanup;}Mark(10);
 if(Image==Parent||Image==Media){S=Failed(26,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(11);
 S=gBS->FreePool(Path);R->PathFreeStatus=S;Path=NULL;if(EFI_ERROR(S)){S=Failed(27,S);goto Cleanup;}Mark(27);R->State=S7pLoadImage;
 S=gBS->HandleProtocol(Image,&gEfiLoadedImageProtocolGuid,(VOID **)&Li);R->LoadedProtocolStatus=S;
 if(EFI_ERROR(S)||!S7pLoadOwned((UINTN)Li,sizeof(*Li))){S=Failed(28,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(12);
 R->ImageParent=(UINTN)Li->ParentHandle;R->ImageDevice=(UINTN)Li->DeviceHandle;
 R->ImageBase=(UINTN)Li->ImageBase;R->ImageSize=Li->ImageSize;R->ImageCodeType=Li->ImageCodeType;R->ImageDataType=Li->ImageDataType;
 if(Li->ParentHandle!=Parent){S=Failed(29,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(13);
 if(Li->DeviceHandle!=Media){S=Failed(30,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(14);
 if(Li->ImageCodeType!=EfiLoaderCode){S=Failed(31,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(15);
 if(Li->ImageDataType!=EfiLoaderData){S=Failed(32,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(16);
 if(!S7pLoadOwned(R->ImageBase,R->ImageSize)||(R->ImageBase&(Alignment-1))!=0||Entry>=R->ImageSize){S=Failed(33,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->ImageEntryRva=Entry;R->ImageEntryAddress=R->ImageBase+Entry;R->ImageBoundsPass=1;Mark(17);
 if(Li->ImageSize!=ExpectedImage){S=Failed(34,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(18);
 if(!FilePathValid(Li->FilePath)){S=Failed(35,EFI_COMPROMISED_DATA);goto Cleanup;}
 N=PathLength(Li->FilePath);R->ImagePathBytes=N;S=gBS->CalculateCrc32(Li->FilePath,N,&Crc);R->ImagePathCrc=Crc;
 if(EFI_ERROR(S)){S=Failed(36,S);goto Cleanup;}Mark(19);R->State=S7pLoadValidated;
 S=gBS->CalculateCrc32(Li->ImageBase,(UINTN)Li->ImageSize,&Crc);R->ImageCrcStatus=S;R->ImageCrc=Crc;
 if(EFI_ERROR(S)){S=Failed(37,S);goto Cleanup;}Mark(20);R->State=S7pLoadCrc;
 if(!S7pLoadDefinedCrc(Buffer,FileBytes,Li->ImageBase,Li->ImageSize,&Crc,&R->ImageDefinedBytes,&R->ImageHeadersBytes)){
  S=Failed(46,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->ImageDefinedCrc=Crc;
 S=Capture(2);if(EFI_ERROR(S)){S=Failed(38,S);goto Cleanup;}Mark(24);
 R->UnloadCalls++;S=UnloadImage(Image);R->UnloadStatus=S;
 if(EFI_ERROR(S)){S=Failed(39,S);goto Cleanup;}Loaded=FALSE;Li=NULL;Mark(21);R->State=S7pLoadUnloaded;
 S=gBS->HandleProtocol(Image,&gEfiLoadedImageProtocolGuid,&Gone);R->UnloadedProtocolStatus=S;R->UnloadedProtocolPointer=(UINTN)Gone;
 if((S!=EFI_INVALID_PARAMETER&&S!=EFI_NOT_FOUND)||Gone!=NULL){S=Failed(40,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(22);
 S=gBS->FreePool(Buffer);R->FileBufferFreeStatus=S;Buffer=NULL;if(EFI_ERROR(S)){S=Failed(19,S);goto Cleanup;}Mark(28);
 S=Capture(3);if(EFI_ERROR(S)){S=Failed(41,S);goto Cleanup;}Mark(25);R->State=S7pLoadAfter;
 S=Timer->GetTimerPeriod(Timer,&Period);R->TimerAfterStatus=S;R->TimerAfterPeriod=Period;
 if(EFI_ERROR(S)||Period!=0){S=Failed(42,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(23);
 for(N=1;N<=3;N++){
  S7P_LOAD_MAP *M=&R->Maps[N];UINT8 *B=(VOID *)(UINTN)M->AllocationAddress;
  if(M->Complete!=1||M->BufferBytes>S7P_LOAD_MAP_MAX||M->AllocationBytes!=M->BufferBytes+256||
  !S7pLoadOwned((UINTN)B,M->AllocationBytes)||!Guard(B)||!Guard(B+128+M->BufferBytes)){
   R->MapGuardFailures++;S=Failed(43,EFI_COMPROMISED_DATA);goto Cleanup;}
 }
 if(R->MapFreeFailures!=0||R->MapGuardFailures!=0){S=Failed(43,EFI_COMPROMISED_DATA);goto Cleanup;}Mark(26);
 Mark(29); // Source contract: no image entry call appears in this module.
 if(R->Flags!=S7P_LOAD_FLAGS_ALL){S=Failed(44,EFI_COMPROMISED_DATA);goto Cleanup;}
 R->State=S7pLoadPassed;R->FinalStatus=EFI_SUCCESS;S=EFI_SUCCESS;
Cleanup:
 if(Loaded&&Image!=Parent&&Image!=Media){R->UnloadCalls++;F=UnloadImage(Image);R->CleanupUnloadStatus=F;if(EFI_ERROR(F)&&!EFI_ERROR(S))S=Failed(45,F);}
 if(Path!=NULL&&S7pLoadOwned((UINTN)Path,4)){F=gBS->FreePool(Path);R->PathFreeStatus=F;if(EFI_ERROR(F))R->CleanupStatus=F;}
 if(Buffer!=NULL&&S7pLoadOwned((UINTN)Buffer,ExpectedBytes)){F=gBS->FreePool(Buffer);R->FileBufferFreeStatus=F;if(EFI_ERROR(F))R->CleanupStatus=F;}
 if(Info!=NULL&&S7pLoadOwned((UINTN)Info,InfoBytes)){F=gBS->FreePool(Info);R->FileInfoFreeStatus=F;if(EFI_ERROR(F))R->CleanupStatus=F;}
 if(File!=NULL&&S7pLoadOwned((UINTN)File,sizeof(*File))){F=File->Close(File);R->FileCloseStatus=F;if(EFI_ERROR(F))R->CleanupStatus=F;}
 if(Volume!=NULL&&S7pLoadOwned((UINTN)Volume,sizeof(*Volume))){F=Volume->Close(Volume);R->VolumeCloseStatus=F;if(EFI_ERROR(F))R->CleanupStatus=F;}
 return S;
}
