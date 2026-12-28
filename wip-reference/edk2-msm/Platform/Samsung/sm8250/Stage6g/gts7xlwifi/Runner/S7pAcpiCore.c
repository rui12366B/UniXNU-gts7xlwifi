/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pAcpiCore.h"
#include <IndustryStandard/Acpi64.h>
#include <Library/BaseMemoryLib.h>

STATIC_ASSERT(sizeof(S7P_ACPI_RECORD)==4096,"record");
STATIC_ASSERT(sizeof(S7P_ACPI_OWNERSHIP)==112,"ownership");
STATIC_ASSERT(sizeof(EFI_ACPI_6_4_ROOT_SYSTEM_DESCRIPTION_POINTER)==36,"RSDP");
STATIC_ASSERT(sizeof(EFI_ACPI_DESCRIPTION_HEADER)==36,"header");
STATIC_ASSERT(sizeof(EFI_ACPI_6_4_FIXED_ACPI_DESCRIPTION_TABLE)==276,"FADT");
STATIC_ASSERT(OFFSET_OF(EFI_ACPI_6_4_FIXED_ACPI_DESCRIPTION_TABLE,XDsdt)==140,"XDsdt");
STATIC_ASSERT(OFFSET_OF(EFI_ACPI_6_4_FIXED_ACPI_DESCRIPTION_TABLE,ArmBootArch)==129,"ArmBootArch");
STATIC_ASSERT(OFFSET_OF(EFI_ACPI_6_4_FIXED_ACPI_DESCRIPTION_TABLE,HypervisorVendorIdentity)==268,"HVI");

STATIC UINT8 Sum (const VOID *Data, UINTN Bytes) {
  const UINT8 *P=Data;UINT8 S=0;UINTN I;
  for(I=0;I<Bytes;I++) S=(UINT8)(S+P[I]);
  return S;
}
STATIC VOID Header (EFI_ACPI_DESCRIPTION_HEADER *H, UINT32 Signature, UINT32 Bytes, UINT8 Revision) {
  H->Signature=Signature;H->Length=Bytes;H->Revision=Revision;
  CopyMem(H->OemId,"S7DIAG",6);H->OemTableId=SIGNATURE_64('S','7','P','D','I','A','G','0');
  H->OemRevision=1;H->CreatorId=SIGNATURE_32('S','7','P','D');H->CreatorRevision=1;
}
STATIC VOID Tables (UINT8 *B, UINT64 Base, UINT16 ArmBootArch) {
  EFI_ACPI_6_4_ROOT_SYSTEM_DESCRIPTION_POINTER *R=(VOID *)(B+S7P_ACPI_RSDP_OFFSET);
  EFI_ACPI_DESCRIPTION_HEADER *X=(VOID *)(B+S7P_ACPI_XSDT_OFFSET);
  EFI_ACPI_6_4_FIXED_ACPI_DESCRIPTION_TABLE *F=(VOID *)(B+S7P_ACPI_FADT_OFFSET);
  EFI_ACPI_DESCRIPTION_HEADER *D=(VOID *)(B+S7P_ACPI_DSDT_OFFSET);
  UINT64 P=Base+S7P_ACPI_FADT_OFFSET;
  ZeroMem(R,36);ZeroMem(X,44);ZeroMem(F,276);ZeroMem(D,36);
  R->Signature=SIGNATURE_64('R','S','D',' ','P','T','R',' ');CopyMem(R->OemId,"S7DIAG",6);
  R->Revision=2;R->Length=36;R->XsdtAddress=Base+S7P_ACPI_XSDT_OFFSET;
  R->Checksum=(UINT8)(0-Sum(R,20));R->ExtendedChecksum=(UINT8)(0-Sum(R,36));
  Header(X,SIGNATURE_32('X','S','D','T'),44,1);CopyMem((UINT8 *)X+36,&P,8);
  X->Checksum=(UINT8)(0-Sum(X,44));
  Header(&F->Header,SIGNATURE_32('F','A','C','P'),276,6);
  F->PreferredPmProfile=EFI_ACPI_6_4_PM_PROFILE_TABLET;
  F->Flags=EFI_ACPI_6_4_HW_REDUCED_ACPI|EFI_ACPI_6_4_PWR_BUTTON|
    EFI_ACPI_6_4_SLP_BUTTON|EFI_ACPI_6_4_FIX_RTC;
  F->ArmBootArch=ArmBootArch;F->MinorVersion=4;
  /* XDsdt is authoritative; no FACS or legacy/fixed/reset/sleep interface. */
  F->XDsdt=Base+S7P_ACPI_DSDT_OFFSET;
  F->Header.Checksum=(UINT8)(0-Sum(F,276));
  Header(D,SIGNATURE_32('D','S','D','T'),36,2);D->Checksum=(UINT8)(0-Sum(D,36));
}
BOOLEAN S7pAcpiAllocationValid (UINT64 Base, UINT64 Bytes) {
  return Bytes==S7P_ACPI_ALLOCATION_BYTES && !(Base&65535) &&
    Base>=S7P_ACPI_POOL_BASE && Base<S7P_ACPI_POOL_END && Bytes<=S7P_ACPI_POOL_END-Base;
}
EFI_STATUS S7pAcpiBuildGraph (VOID *Buffer, UINTN Bytes, UINT64 Base, UINT16 ArmBootArch) {
  if(Buffer==NULL || Bytes!=S7P_ACPI_ALLOCATION_BYTES || !S7pAcpiAllocationValid(Base,Bytes) || ArmBootArch!=1)
    return EFI_INVALID_PARAMETER;
  SetMem(Buffer,Bytes,0xA7);Tables(Buffer,Base,ArmBootArch);return EFI_SUCCESS;
}
BOOLEAN S7pAcpiGraphValid (const VOID *Buffer, UINTN Bytes, UINT64 Base, UINT16 ArmBootArch) {
  UINT8 Expected[S7P_ACPI_USED_BYTES];const UINT8 *P=Buffer;UINTN I;
  if(Buffer==NULL || Bytes!=S7P_ACPI_ALLOCATION_BYTES || !S7pAcpiAllocationValid(Base,Bytes) || ArmBootArch!=1)
    return FALSE;
  SetMem(Expected,sizeof(Expected),0xA7);Tables(Expected,Base,ArmBootArch);
  if(CompareMem(Buffer,Expected,sizeof(Expected))!=0) return FALSE;
  for(I=sizeof(Expected);I<Bytes;I++) if(P[I]!=0xA7) return FALSE;
  return TRUE;
}
STATIC BOOLEAN Descriptor (const UINT8 *Map, UINTN Offset, EFI_MEMORY_DESCRIPTOR *D, UINT64 *End) {
  CopyMem(D,Map+Offset,sizeof(*D));
  if(D->Type>=EfiMaxMemoryType || (D->PhysicalStart&4095) || D->NumberOfPages==0 ||
     D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/4096) return FALSE;
  *End=D->PhysicalStart+D->NumberOfPages*4096;return TRUE;
}
STATIC BOOLEAN MapValid (const VOID *Map, UINTN Bytes, UINTN Stride, UINT32 Version,
                       UINT64 Base, UINT64 AllocationBytes, UINT32 Type,
                       UINT64 *Count, UINT64 *Covered) {
  EFI_MEMORY_DESCRIPTOR D,E;UINT64 End,EndE,Cursor,Next;UINTN I,J;const UINT8 *P=Map;
  if(Count==NULL || Covered==NULL) return FALSE;
  *Count=0;*Covered=0;
  if(Map==NULL || Bytes==0 || Bytes>S7P_ACPI_MAP_CAPACITY || Stride<sizeof(D) ||
     Stride>4096 || (Stride&7) || Bytes%Stride || Version!=EFI_MEMORY_DESCRIPTOR_VERSION ||
     !S7pAcpiAllocationValid(Base,AllocationBytes)) return FALSE;
  for(I=0;I<Bytes;I+=Stride) {
    if(!Descriptor(P,I,&D,&End)) return FALSE;
    for(J=0;J<I;J+=Stride) {
      if(!Descriptor(P,J,&E,&EndE) || (D.PhysicalStart<EndE && E.PhysicalStart<End)) return FALSE;
    }
    if(D.PhysicalStart<Base+AllocationBytes && Base<End &&
       (D.Type!=Type || (D.Attribute&EFI_MEMORY_RUNTIME) || !(D.Attribute&EFI_MEMORY_WB) ||
        (Type==EfiACPIReclaimMemory && ((D.PhysicalStart&65535) || (End&65535))))) return FALSE;
  }
  Cursor=Base;
  while(Cursor<Base+AllocationBytes) {
    Next=Cursor;
    for(I=0;I<Bytes;I+=Stride) {
      if(!Descriptor(P,I,&D,&End)) return FALSE;
      if(D.Type==Type && D.PhysicalStart<=Cursor && Cursor<End)
        Next=End<Base+AllocationBytes?End:Base+AllocationBytes;
    }
    if(Next==Cursor) return FALSE;
    Cursor=Next;
  }
  *Count=Bytes/Stride;*Covered=AllocationBytes;return TRUE;
}
BOOLEAN S7pAcpiMapValid (const VOID *Map, UINTN Bytes, UINTN Stride, UINT32 Version,
                       UINT64 Base, UINT64 AllocationBytes, UINT64 *Count, UINT64 *Covered) {
  return MapValid(Map,Bytes,Stride,Version,Base,AllocationBytes,EfiACPIReclaimMemory,Count,Covered);
}
BOOLEAN S7pAcpiBeforeMapValid (const VOID *Map, UINTN Bytes, UINTN Stride, UINT32 Version,
                             UINT64 Base, UINT64 AllocationBytes) {
  UINT64 Count,Covered;
  return MapValid(Map,Bytes,Stride,Version,Base,AllocationBytes,EfiConventionalMemory,&Count,&Covered);
}
