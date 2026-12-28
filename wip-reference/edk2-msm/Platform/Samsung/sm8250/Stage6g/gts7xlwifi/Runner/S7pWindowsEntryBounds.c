/** Pure checks; no UEFI service, hardware, allocation or output. */
#include "S7pWindowsEntry.h"
STATIC VOID Copy(VOID *D,CONST VOID *S,UINTN N){UINT8 *A=D;CONST UINT8 *B=S;while(N--!=0)*A++=*B++;}
STATIC UINT16 U16(CONST UINT8 *B){return (UINT16)(B[0]|((UINT16)B[1]<<8));}
STATIC UINT32 U32(CONST UINT8 *B){return (UINT32)U16(B)|((UINT32)U16(B+2)<<16);}
STATIC BOOLEAN Range(UINT64 B,UINT64 N,UINT64 L,UINT64 E){return N!=0&&B>=L&&B<E&&N<=E-B;}
BOOLEAN S7pEntryOwned(UINT64 B,UINT64 N){return Range(B,N,S7P_ENTRY_POOL_BASE,S7P_ENTRY_POOL_END);}
STATIC BOOLEAN Allowed(CONST EFI_MEMORY_DESCRIPTOR *D,UINT64 N){
 if(D->Type==EfiReservedMemoryType)return TRUE;
 if(S7pEntryOwned(D->PhysicalStart,N))return TRUE;
 if(D->Type==EfiBootServicesData &&
 (Range(D->PhysicalStart,N,S7P_ENTRY_POOL_BASE,0xCE000000ULL)||
 Range(D->PhysicalStart,N,0xCF000000ULL,0xCF011000ULL)||
 Range(D->PhysicalStart,N,0xCF020000ULL,0xCF030000ULL)))return TRUE;
 return D->Type==EfiBootServicesCode&&Range(D->PhysicalStart,N,0xCE000000ULL,0xCE700000ULL);
}
BOOLEAN S7pEntryMapValidate(S7P_ENTRY_MAP *R,CONST VOID *P,UINTN Bytes,UINTN Stride,UINT32 V){
 UINTN I,J,C;UINT64 N,E,N2,E2;EFI_MEMORY_DESCRIPTOR D,D2;CONST UINT8 *B=P;
 if(R==NULL)return FALSE;
 R->InvalidField=0;R->ConventionalBytes=0;R->LargestConventional=0;R->Count=0;
 if(P==NULL||Bytes==0||Bytes>S7P_ENTRY_MAP_MAX||Stride<sizeof(D)||Stride>256||
 (Stride&7)!=0||Bytes%Stride!=0||V!=EFI_MEMORY_DESCRIPTOR_VERSION){R->InvalidField=1;return FALSE;}
 C=Bytes/Stride;if(C==0||C>4096){R->InvalidField=2;return FALSE;}R->Count=C;
 for(I=0;I<C;I++){
  Copy(&D,B+I*Stride,sizeof(D));
  if(D.Type>=EfiMaxMemoryType||D.NumberOfPages==0||D.NumberOfPages>MAX_UINT64/4096||
  (D.PhysicalStart&4095)!=0||D.VirtualStart!=0||
  (((D.Attribute&EFI_MEMORY_RUNTIME)!=0)!=(D.Type==EfiRuntimeServicesCode||D.Type==EfiRuntimeServicesData))){R->InvalidField=3;return FALSE;}
  N=D.NumberOfPages*4096;if(N>MAX_UINT64-D.PhysicalStart){R->InvalidField=4;return FALSE;}E=D.PhysicalStart+N;
  if(!Allowed(&D,N)){R->InvalidField=5;return FALSE;}
  if((D.Attribute&EFI_MEMORY_RUNTIME)!=0&&((D.PhysicalStart|N)&65535)!=0){R->InvalidField=6;return FALSE;}
  for(J=0;J<I;J++){Copy(&D2,B+J*Stride,sizeof(D2));N2=D2.NumberOfPages*4096;E2=D2.PhysicalStart+N2;
   if(D.PhysicalStart<E2&&D2.PhysicalStart<E){R->InvalidField=7;return FALSE;}}
  if(D.Type==EfiConventionalMemory){
   if(!S7pEntryOwned(D.PhysicalStart,N)||R->ConventionalBytes>MAX_UINT64-N){R->InvalidField=8;return FALSE;}
   R->ConventionalBytes+=N;if(N>R->LargestConventional)R->LargestConventional=N;
  }
  if(I<8){R->Samples[I].Type=D.Type;R->Samples[I].PhysicalStart=D.PhysicalStart;
   R->Samples[I].VirtualStart=D.VirtualStart;R->Samples[I].NumberOfPages=D.NumberOfPages;
   R->Samples[I].Attribute=D.Attribute;R->Samples[I].OriginalIndex=I;}
 }
 return TRUE;
}
BOOLEAN S7pEntryPeValidate(CONST VOID *P,UINTN Bytes,UINT64 Expected,UINT64 *Entry,UINT64 *Align){
 CONST UINT8 *B=P,*O,*S,*Prev;UINT32 Pe,Size,H,Rva,A,F,Dir,DirSize,Ndir;UINT16 N,Opt,Ch;UINTN I,J;
 UINT32 Vs,Va,Raw,RawSize,Flags,Span,PrevVa,PrevSpan;BOOLEAN EntryFound=FALSE;
 if(P==NULL||Entry==NULL||Align==NULL||Bytes<64||Bytes>8304640||Expected==0||Expected>S7P_ENTRY_POOL_END-S7P_ENTRY_POOL_BASE||U16(B)!=0x5A4D)return FALSE;
 Pe=U32(B+60);if(Pe<64||Pe>Bytes||Bytes-Pe<24||U32(B+Pe)!=0x4550||U16(B+Pe+4)!=0xAA64)return FALSE;
 N=U16(B+Pe+6);Opt=U16(B+Pe+20);Ch=U16(B+Pe+22);
 if(N==0||N>96||Opt!=240||(Ch&2)==0||(Ch&1)!=0||Opt>Bytes-Pe-24)return FALSE;
 O=B+Pe+24;if(U16(O)!=0x20B||U16(O+68)!=10)return FALSE;
 Size=U32(O+56);H=U32(O+60);Rva=U32(O+16);A=U32(O+32);F=U32(O+36);Ndir=U32(O+108);
 if(Size!=Expected||A<4096||A>65536||(A&(A-1))!=0||Size%A!=0||F<512||F>65536||F>A||(F&(F-1))!=0||
 H==0||H>Bytes||H>Size||H%F!=0||Rva==0||Rva>=Size||(Rva&3)!=0||Ndir!=16||
 (UINT64)Pe+24+Opt+(UINT64)N*40>H)return FALSE;
 Dir=U32(O+112+5*8);DirSize=U32(O+116+5*8);
 if(Dir==0||DirSize<8||Dir>=Size||DirSize>Size-Dir)return FALSE;
 // Certificate directory addresses file offsets, not image RVAs.
 Dir=U32(O+112+4*8);DirSize=U32(O+116+4*8);
 if(Dir==0||DirSize<8||(Dir&7)!=0||Dir>Bytes||DirSize>Bytes-Dir)return FALSE;
 for(I=0;I<N;I++){
  S=O+Opt+I*40;Vs=U32(S+8);Va=U32(S+12);RawSize=U32(S+16);Raw=U32(S+20);Flags=U32(S+36);
  Span=Vs!=0?Vs:RawSize;
  if(Span==0||Va<H||Va%A!=0||Va>=Size||Span>Size-Va||RawSize>Size-Va||
   (RawSize!=0&&(Raw<H||Raw%F!=0||Raw>Bytes||RawSize>Bytes-Raw||RawSize%F!=0)))return FALSE;
  for(J=0;J<I;J++){
   Prev=O+Opt+J*40;PrevVa=U32(Prev+12);PrevSpan=U32(Prev+8);if(PrevSpan==0)PrevSpan=U32(Prev+16);
   if(Va<(UINT64)PrevVa+PrevSpan&&PrevVa<(UINT64)Va+Span)return FALSE;
  }
  if(Rva>=Va&&Rva-Va<Span&&(Flags&0x20000000U)!=0)EntryFound=TRUE;
 }
 if(!EntryFound)return FALSE;
 *Entry=Rva;*Align=A;return TRUE;
}
STATIC UINT32 CrcPart(UINT32 C,CONST UINT8 *B,UINTN N){
 UINTN I,J;for(I=0;I<N;I++){C^=B[I];for(J=0;J<8;J++)C=(C>>1)^((0U-(C&1U))&0xEDB88320U);}return C;
}
UINT32 S7pEntryCrc32(CONST VOID *Data,UINTN Bytes){
 if(Data==NULL&&Bytes!=0)return 0;
 return ~CrcPart(0xFFFFFFFFU,Data,Bytes);
}
BOOLEAN S7pEntryDefinedCrc(CONST VOID *File,UINTN Bytes,CONST VOID *Loaded,
 UINT64 ImageSize,UINT32 *Crc,UINT64 *DefinedBytes,UINT64 *HeaderBytes){
 CONST UINT8 *B=File,*L=Loaded,*O,*S;UINT64 Entry,Align,Total;UINT32 C,Pe,H,Span,Va;UINT16 N;UINTN I;
 if(Loaded==NULL||Crc==NULL||DefinedBytes==NULL||HeaderBytes==NULL||
 !S7pEntryPeValidate(File,Bytes,ImageSize,&Entry,&Align))return FALSE;
 Pe=U32(B+60);O=B+Pe+24;H=U32(O+60);N=U16(B+Pe+6);Total=H;
 C=CrcPart(0xFFFFFFFFU,L,H);
 for(I=0;I<N;I++){
  S=O+240+I*40;Span=U32(S+8);if(Span==0)Span=U32(S+16);Va=U32(S+12);
  if(Total>ImageSize-Span)return FALSE;
  C=CrcPart(C,L+Va,Span);Total+=Span;
 }
 *Crc=~C;*DefinedBytes=Total;*HeaderBytes=H;return TRUE;
}

// Validate the complete Core-owned allocation before bounded byte capture.
// Zero-size non-NULL ExitData may still be a pool block requiring FreePool.
BOOLEAN S7pEntryExitDataBounds(UINT64 Address,UINT64 Bytes,UINT64 *CopyBytes){
 if(CopyBytes==NULL)return FALSE;
 *CopyBytes=0;
 if(Address==0)return Bytes==0;
 if(!S7pEntryOwned(Address,Bytes==0?1:Bytes))return FALSE;
 *CopyBytes=Bytes<1024?Bytes:1024;return TRUE;
}
