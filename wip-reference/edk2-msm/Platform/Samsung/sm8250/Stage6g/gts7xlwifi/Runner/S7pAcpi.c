/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pAcpiCore.h"
#include <Guid/Acpi.h>
#include <Protocol/LoadedImage.h>
#include <Library/BaseMemoryLib.h>

STATIC EFI_GUID mPrivateGuid=S7P_ACPI_OWNERSHIP_GUID;
STATIC S7P_ACPI_RECORD mRecord={.Magic=S7P_ACPI_MAGIC};
STATIC S7P_ACPI_OWNERSHIP mOwnership={.Magic=S7P_ACPI_MAGIC};
STATIC BOOLEAN mAttempted;
typedef struct { UINT64 Before[8];UINT8 Bytes[S7P_ACPI_MAP_CAPACITY];UINT64 After[8]; } MAP_BUFFER;
STATIC_ASSERT(OFFSET_OF(MAP_BUFFER,Bytes)==64,"map alignment");
STATIC_ASSERT(OFFSET_OF(MAP_BUFFER,After)==65600,"map tail");
STATIC MAP_BUFFER mBeforeMap,mAfterMap;

STATIC BOOLEAN Range (UINT64 Base, UINT64 Bytes, UINT64 Start, UINT64 Size) {
  return Size!=0 && Start>=Base && Start-Base<Bytes && Size<=Bytes-(Start-Base);
}
STATIC BOOLEAN Pool (UINT64 Start, UINT64 Size) {
  return Range(S7P_ACPI_POOL_BASE,S7P_ACPI_POOL_END-S7P_ACPI_POOL_BASE,Start,Size);
}
STATIC BOOLEAN Guard (const MAP_BUFFER *M) {
  const UINT8 *Before=(const UINT8 *)M->Before,*After=(const UINT8 *)M->After;
  UINTN I;for(I=0;I<64;I++) if(Before[I]!=0xA7 || After[I]!=0xA7) return FALSE;
  return TRUE;
}
STATIC EFI_STATUS StCrc (EFI_BOOT_SERVICES *Bs, EFI_SYSTEM_TABLE *St, UINT64 *Stored, UINT64 *Computed) {
  EFI_SYSTEM_TABLE Copy;UINT32 Crc=0;EFI_STATUS S;
  if(!Pool((UINTN)St,sizeof(*St)) || St->Hdr.Signature!=EFI_SYSTEM_TABLE_SIGNATURE ||
     St->Hdr.HeaderSize!=sizeof(*St)) return EFI_COMPROMISED_DATA;
  CopyMem(&Copy,St,sizeof(Copy));*Stored=Copy.Hdr.CRC32;Copy.Hdr.CRC32=0;
  S=Bs->CalculateCrc32(&Copy,sizeof(Copy),&Crc);*Computed=Crc;
  if(EFI_ERROR(S)) return S;
  return Crc==*Stored?EFI_SUCCESS:EFI_CRC_ERROR;
}
/* Never overwrite another firmware publisher. Limits are a local diagnostic
   admission bound, not a general UEFI ConfigurationTable size restriction. */
STATIC EFI_STATUS Config (EFI_SYSTEM_TABLE *St, UINT64 OurRsdp, UINT64 *Own, UINT64 *Foreign) {
  UINTN I;*Own=0;*Foreign=0;
  if(St->NumberOfTableEntries>64 || (St->NumberOfTableEntries &&
     !Pool((UINTN)St->ConfigurationTable,St->NumberOfTableEntries*sizeof(EFI_CONFIGURATION_TABLE))))
    return EFI_COMPROMISED_DATA;
  for(I=0;I<St->NumberOfTableEntries;I++) {
    EFI_CONFIGURATION_TABLE *T=&St->ConfigurationTable[I];
    if(CompareMem(&T->VendorGuid,&gEfiAcpi10TableGuid,sizeof(EFI_GUID))==0) (*Foreign)++;
    if(CompareMem(&T->VendorGuid,&gEfiAcpi20TableGuid,sizeof(EFI_GUID))==0) {
      if(OurRsdp && (UINTN)T->VendorTable==OurRsdp) (*Own)++;else (*Foreign)++;
    }
  }
  return EFI_SUCCESS;
}
STATIC EFI_STATUS Capture (EFI_BOOT_SERVICES *Bs, BOOLEAN Before) {
  MAP_BUFFER *M=Before?&mBeforeMap:&mAfterMap;UINTN Bytes=sizeof(M->Bytes),Key=0,Stride=0;
  UINT32 Version=0,Crc=0;EFI_STATUS S,C;
  SetMem(M,sizeof(*M),0xA7);
  S=Bs->GetMemoryMap(&Bytes,(EFI_MEMORY_DESCRIPTOR *)M->Bytes,&Key,&Stride,&Version);
  C=EFI_NOT_READY;
  if(!EFI_ERROR(S) && Bytes<=sizeof(M->Bytes) && Guard(M)) C=Bs->CalculateCrc32(M->Bytes,Bytes,&Crc);
  if(Before) {
    mRecord.BeforeMapStatus=S;mRecord.BeforeMapBuffer=(UINTN)M->Bytes;mRecord.BeforeMapCapacity=sizeof(M->Bytes);
    mRecord.BeforeMapBytes=Bytes;mRecord.BeforeMapKey=Key;mRecord.BeforeMapStride=Stride;mRecord.BeforeMapVersion=Version;
    mRecord.BeforeMapCrcStatus=C;mRecord.BeforeMapCrc=Crc;mRecord.BeforeMapGuardBefore=(UINTN)M->Before;
    mRecord.BeforeMapGuardAfter=(UINTN)M->After;mRecord.BeforeMapGuardsValid=Guard(M);
  } else {
    mRecord.MapStatus=S;mRecord.MapBuffer=(UINTN)M->Bytes;mRecord.MapCapacity=sizeof(M->Bytes);
    mRecord.MapBytes=Bytes;mRecord.MapKey=Key;mRecord.MapStride=Stride;mRecord.MapVersion=Version;
    mRecord.MapCrcStatus=C;mRecord.MapCrc=Crc;mRecord.MapGuardBefore=(UINTN)M->Before;
    mRecord.MapGuardAfter=(UINTN)M->After;mRecord.MapGuardsValid=Guard(M);
  }
  if(EFI_ERROR(S)) return S;
  if(Bytes>sizeof(M->Bytes) || !Guard(M)) return EFI_COMPROMISED_DATA;
  return C;
}
STATIC EFI_STATUS Identity (EFI_BOOT_SERVICES *Bs, EFI_HANDLE Parent,
                           const volatile S7P_PSCI_QUERY_RECORD *Evidence) {
  EFI_LOADED_IMAGE_PROTOCOL *Li=NULL;EFI_STATUS S;
  S=Bs->HandleProtocol(Parent,&gEfiLoadedImageProtocolGuid,(VOID **)&Li);mRecord.ParentImageStatus=S;
  if(EFI_ERROR(S)) return S;
  if(Li==NULL || !Pool((UINTN)Li,sizeof(*Li))) return EFI_COMPROMISED_DATA;
  mRecord.ParentImageBase=(UINTN)Li->ImageBase;mRecord.ParentImageBytes=Li->ImageSize;
  if(!Pool((UINTN)Li->ImageBase,Li->ImageSize) || Li->ImageCodeType!=EfiBootServicesCode ||
     Li->ImageDataType!=EfiBootServicesData ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)S7pAcpiInstall,4) ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)&mRecord,sizeof(mRecord)) ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)&mOwnership,sizeof(mOwnership)) ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)&mBeforeMap,sizeof(mBeforeMap)) ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)&mAfterMap,sizeof(mAfterMap)) ||
     !Range((UINTN)Li->ImageBase,Li->ImageSize,(UINTN)Evidence,sizeof(*Evidence))) return EFI_COMPROMISED_DATA;
  mRecord.OwnedDataValid=1;return EFI_SUCCESS;
}
STATIC VOID Defaults (VOID) {
  mRecord.AllocateStatus=EFI_NOT_READY;mRecord.PsciGateStatus=EFI_NOT_READY;
  mRecord.GraphBuildStatus=EFI_NOT_READY;mRecord.TablesCrcStatus=EFI_NOT_READY;
  mRecord.PrivateInstallStatus=EFI_NOT_READY;mRecord.ConfigInstallStatus=EFI_NOT_READY;
  mRecord.SystemTableCrcStatus=EFI_NOT_READY;mRecord.BeforeSystemTableCrcStatus=EFI_NOT_READY;
  mRecord.MapStatus=EFI_NOT_READY;mRecord.MapCrcStatus=EFI_NOT_READY;
  mRecord.BeforeMapStatus=EFI_NOT_READY;mRecord.BeforeMapCrcStatus=EFI_NOT_READY;
  mRecord.ConfigRemoveStatus=EFI_NOT_READY;mRecord.PrivateRemoveStatus=EFI_NOT_READY;
  mRecord.FreePagesStatus=EFI_NOT_READY;mRecord.ParentImageStatus=EFI_NOT_READY;
  mRecord.PrivateVerifyStatus=EFI_NOT_READY;
}
EFI_STATUS EFIAPI S7pAcpiInstall (EFI_HANDLE Parent, EFI_SYSTEM_TABLE *St,
                                const volatile S7P_PSCI_QUERY_RECORD *Evidence) {
  EFI_BOOT_SERVICES *Bs=NULL;EFI_PHYSICAL_ADDRESS Base=0;EFI_HANDLE Private=NULL;
  EFI_STATUS S,Scan;UINT64 Own=0,Foreign=0;UINT16 Arm=0;UINT32 Crc=0;VOID *Existing=NULL;
  BOOLEAN Pages=FALSE,PrivatePresent=FALSE,ConfigAttempted=FALSE;
  if(mAttempted) return EFI_ALREADY_STARTED;
  mAttempted=TRUE;ZeroMem(&mRecord,sizeof(mRecord));Defaults();
  mRecord.Magic=S7P_ACPI_MAGIC;mRecord.Revision=1;mRecord.Bytes=sizeof(mRecord);mRecord.State=1;
  mRecord.InstallCalls=1;mRecord.ParentHandle=(UINTN)Parent;mRecord.SystemTable=(UINTN)St;
  mRecord.PsciRecordAddress=(UINTN)Evidence;mRecord.PsciRecordBytes=sizeof(*Evidence);
  if(Parent==NULL || Evidence==NULL || !Pool((UINTN)St,sizeof(*St)) ||
     St->Hdr.Signature!=EFI_SYSTEM_TABLE_SIGNATURE || St->Hdr.HeaderSize!=sizeof(*St) ||
     !Pool((UINTN)St->BootServices,sizeof(EFI_BOOT_SERVICES))) {S=EFI_INVALID_PARAMETER;goto Failed;}
  Bs=St->BootServices;mRecord.BootServices=(UINTN)Bs;
  if(Bs->Hdr.Signature!=EFI_BOOT_SERVICES_SIGNATURE || Bs->Hdr.HeaderSize!=sizeof(*Bs) ||
     !Bs->AllocatePages || !Bs->FreePages || !Bs->GetMemoryMap || !Bs->CalculateCrc32 ||
     !Bs->InstallConfigurationTable || !Bs->InstallProtocolInterface ||
     !Bs->UninstallProtocolInterface || !Bs->HandleProtocol || !Bs->LocateProtocol) {
    S=EFI_UNSUPPORTED;goto Failed;
  }
  S=Identity(Bs,Parent,Evidence);if(EFI_ERROR(S)) goto Failed;
  S=StCrc(Bs,St,&mRecord.BeforeSystemTableCrcStored,&mRecord.BeforeSystemTableCrcComputed);
  mRecord.BeforeSystemTableCrcStatus=S;if(EFI_ERROR(S)) goto Failed;
  S=S7pPsciGetDiagnosticArmBootArch(Evidence,&Arm);mRecord.PsciGateStatus=S;
  if(EFI_ERROR(S)) goto Failed;
  if(Arm!=1) {S=EFI_COMPROMISED_DATA;goto Failed;}mRecord.ArmBootArch=Arm;
  S=Config(St,0,&Own,&Foreign);if(EFI_ERROR(S)) goto Failed;
  if(Foreign) {S=EFI_ALREADY_STARTED;goto Failed;}
  S=Bs->LocateProtocol(&mPrivateGuid,NULL,&Existing);
  if(S!=EFI_NOT_FOUND) {S=EFI_ERROR(S)?S:EFI_ALREADY_STARTED;goto Failed;}
  S=Capture(Bs,TRUE);if(EFI_ERROR(S)) goto Failed;
  S=Bs->AllocatePages(AllocateAnyPages,EfiACPIReclaimMemory,16,&Base);
  mRecord.AllocateStatus=S;if(EFI_ERROR(S)) goto Failed;Pages=TRUE;
  mRecord.AllocationBase=Base;mRecord.AllocationBytes=65536;mRecord.AllocationPages=16;
  if(!S7pAcpiAllocationValid(Base,65536)) {S=EFI_COMPROMISED_DATA;goto Failed;}
  mRecord.BeforeRangeConventional=S7pAcpiBeforeMapValid(mBeforeMap.Bytes,mRecord.BeforeMapBytes,
    mRecord.BeforeMapStride,(UINT32)mRecord.BeforeMapVersion,Base,65536);
  if(!mRecord.BeforeRangeConventional) {S=EFI_COMPROMISED_DATA;goto Failed;}
  S=S7pAcpiBuildGraph((VOID *)(UINTN)Base,65536,Base,Arm);mRecord.GraphBuildStatus=S;
  if(EFI_ERROR(S)) goto Failed;
  mRecord.GraphValid=S7pAcpiGraphValid((VOID *)(UINTN)Base,65536,Base,Arm);
  if(!mRecord.GraphValid) {S=EFI_COMPROMISED_DATA;goto Failed;}
  S=Bs->CalculateCrc32((VOID *)(UINTN)Base,65536,&Crc);mRecord.TablesCrcStatus=S;mRecord.TablesCrc=Crc;
  if(EFI_ERROR(S)) goto Failed;
  mRecord.RsdpAddress=Base;mRecord.XsdtAddress=Base+64;mRecord.FadtAddress=Base+128;mRecord.DsdtAddress=Base+416;
  mRecord.RsdpBytes=36;mRecord.XsdtBytes=44;mRecord.FadtBytes=276;mRecord.DsdtBytes=36;
  ZeroMem(&mOwnership,sizeof(mOwnership));mOwnership.Magic=S7P_ACPI_MAGIC;mOwnership.Revision=1;
  mOwnership.Bytes=sizeof(mOwnership);mOwnership.ParentHandle=(UINTN)Parent;
  mOwnership.RecordAddress=(UINTN)&mRecord;mOwnership.RecordBytes=sizeof(mRecord);
  mOwnership.PsciRecordAddress=(UINTN)Evidence;mOwnership.AllocationBase=Base;mOwnership.AllocationBytes=65536;
  mOwnership.RsdpAddress=Base;mOwnership.XsdtAddress=Base+64;mOwnership.FadtAddress=Base+128;
  mOwnership.DsdtAddress=Base+416;mOwnership.ArmBootArch=Arm;
  mRecord.PrivateInterface=(UINTN)&mOwnership;mRecord.PrivateInterfaceBytes=sizeof(mOwnership);
  S=Bs->InstallProtocolInterface(&Private,&mPrivateGuid,EFI_NATIVE_INTERFACE,&mOwnership);
  mRecord.PrivateInstallStatus=S;mRecord.PrivateHandle=(UINTN)Private;
  if(EFI_ERROR(S)) goto Failed;
  PrivatePresent=TRUE;
  Existing=NULL;S=Bs->HandleProtocol(Private,&mPrivateGuid,&Existing);mRecord.PrivateVerifyStatus=S;
  if(EFI_ERROR(S)) goto Failed;
  if(Existing!=&mOwnership) {S=EFI_COMPROMISED_DATA;goto Failed;}
  ConfigAttempted=TRUE;S=Bs->InstallConfigurationTable(&gEfiAcpi20TableGuid,(VOID *)(UINTN)Base);
  mRecord.ConfigInstallStatus=S;if(EFI_ERROR(S)) goto Failed;
  S=Config(St,Base,&Own,&Foreign);mRecord.ConfigMatches=Own;
  mRecord.ConfigTableAddress=(UINTN)St->ConfigurationTable;mRecord.ConfigTableEntries=St->NumberOfTableEntries;
  if(EFI_ERROR(S)) goto Failed;
  if(Own!=1 || Foreign!=0) {S=EFI_COMPROMISED_DATA;goto Failed;}
  S=StCrc(Bs,St,&mRecord.SystemTableCrcStored,&mRecord.SystemTableCrcComputed);
  mRecord.SystemTableCrcStatus=S;if(EFI_ERROR(S)) goto Failed;
  S=Capture(Bs,FALSE);if(EFI_ERROR(S)) goto Failed;
  mRecord.MapValid=S7pAcpiMapValid(mAfterMap.Bytes,mRecord.MapBytes,mRecord.MapStride,
    (UINT32)mRecord.MapVersion,Base,65536,&mRecord.MapDescriptorCount,&mRecord.ReclaimCoveredBytes);
  if(!mRecord.MapValid || !S7pAcpiGraphValid((VOID *)(UINTN)Base,65536,Base,Arm)) {
    S=EFI_COMPROMISED_DATA;goto Failed;
  }
  mRecord.CompleteCalls=1;mRecord.State=2;mRecord.Ready=1;return EFI_SUCCESS;
Failed:
  mRecord.Failure=S;mRecord.State=255;mRecord.Ready=0;
  if(Bs && (Pages || PrivatePresent || ConfigAttempted)) {
    mRecord.RollbackAttempted=1;
    Scan=Config(St,Base,&Own,&Foreign);
    if(!EFI_ERROR(Scan) && Own==1) {
      mRecord.ConfigRemoveStatus=Bs->InstallConfigurationTable(&gEfiAcpi20TableGuid,NULL);
      Scan=Config(St,Base,&Own,&Foreign);
    }
    /* On uncertainty retain resources. Never free referenced table memory. */
    if(EFI_ERROR(Scan) || Own!=0 || Foreign!=0) {mRecord.Retained=1;return S;}
    mRecord.ConfigRemoved=1;
    if(PrivatePresent) {
      mRecord.PrivateRemoveStatus=Bs->UninstallProtocolInterface(Private,&mPrivateGuid,&mOwnership);
      if(EFI_ERROR(mRecord.PrivateRemoveStatus)) {mRecord.Retained=1;return S;}
      mRecord.PrivateRemoved=1;
    }
    if(Pages) {
      mRecord.FreePagesStatus=Bs->FreePages(Base,16);
      if(EFI_ERROR(mRecord.FreePagesStatus)) mRecord.Retained=1;else mRecord.PagesFreed=1;
    }
  }
  return S;
}
const volatile S7P_ACPI_RECORD *EFIAPI S7pAcpiGetRecord (UINTN *Bytes) {
  if(Bytes) *Bytes=sizeof(mRecord);
  return &mRecord;
}
