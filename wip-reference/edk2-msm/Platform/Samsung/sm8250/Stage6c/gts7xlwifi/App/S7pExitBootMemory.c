/** @file Checked map/CRC operations shared with the native sanitizer harness.
  No BS, no runtime/protocol call, no allocation, no printing or hardware access.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "S7pExitBootMemory.h"
STATIC VOID Zero(VOID *P,UINTN N){UINT8 *B=P;while(N--!=0)*B++=0;}
STATIC VOID Copy(VOID *D,CONST VOID *S,UINTN N){UINT8 *A=D;CONST UINT8 *B=S;while(N--!=0)*A++=*B++;}
STATIC BOOLEAN Range(UINT64 B,UINT64 N,UINT64 L,UINT64 E){return N!=0 && B>=L && B<E && N<=E-B;}
BOOLEAN S7pEbsOwnedPool(UINT64 B,UINT64 N){return Range(B,N,S7P_EBS_POOL_BASE,S7P_EBS_POOL_END);}
UINT32 S7pEbsCrc32(CONST VOID *P,UINTN N,UINTN Off,UINTN Z){
 CONST UINT8 *B=P;UINT32 C=0xFFFFFFFFU;UINTN I,J;UINT8 V;
 for(I=0;I<N;I++){V=(I>=Off && I-Off<Z)?0:B[I];C^=V;
  for(J=0;J<8;J++)C=(C>>1)^((0U-(C&1U))&0xEDB88320U);}
 return ~C;
}
BOOLEAN S7pEbsTableValid(CONST EFI_TABLE_HEADER *H,UINTN N,UINT64 Sig){
 return H!=NULL && H->Signature==Sig && H->HeaderSize>=sizeof(*H) &&
 H->HeaderSize<=N && H->Reserved==0 && H->CRC32==S7pEbsCrc32(H,H->HeaderSize,OFFSET_OF(EFI_TABLE_HEADER,CRC32),4);
}
BOOLEAN S7pEbsAllZero(CONST VOID *P,UINTN N){CONST UINT8 *B=P;while(N--!=0)if(*B++!=0)return FALSE;return TRUE;}
VOID S7pEbsFillGuard(VOID *P,UINTN N){UINT8 *B=P;while(N--!=0)*B++=S7P_EBS_GUARD_BYTE;}
BOOLEAN S7pEbsGuardValid(CONST VOID *P,UINTN N){CONST UINT8 *B=P;while(N--!=0)if(*B++!=S7P_EBS_GUARD_BYTE)return FALSE;return TRUE;}
STATIC BOOLEAN CounterPointer(CONST volatile UINT64 *P,UINT64 Base){
 UINT64 V=(UINT64)(UINTN)P;return (V&7)==0 && Range(V,8,Base,Base+4096);
}
BOOLEAN S7pEbsHandoffValid(CONST S7P_EBS_HANDOFF *H,EFI_HANDLE Child,EFI_SYSTEM_TABLE *St){
 UINT64 Fn;
 if(H==NULL || H->Magic!=S7P_EBS_HANDOFF_MAGIC || H->Version!=S7P_EBS_VERSION ||
 H->Size!=sizeof(*H) || H->Crc32>MAX_UINT32 ||
 H->Crc32!=S7pEbsCrc32(H,sizeof(*H),OFFSET_OF(S7P_EBS_HANDOFF,Crc32),8) ||
 H->Reserved[0]!=0 || H->ParentImageHandle==NULL || H->ChildImageHandle!=Child ||
 Child==NULL || H->SystemTable!=St || St==NULL || H->Record!=(VOID *)(UINTN)S7P_EBS_RECORD_ADDRESS ||
 H->RuntimeArch==NULL || H->Timer==NULL || H->Cpu==NULL || H->Terminal==NULL ||
 !S7pEbsOwnedPool((UINTN)St,sizeof(*St)) ||
 !S7pEbsOwnedPool((UINTN)H->Cpu,sizeof(*H->Cpu)) ||
 !S7pEbsOwnedPool((UINTN)H->Timer,sizeof(*H->Timer)) ||
 !S7pEbsOwnedPool(H->ParentImageBase,H->ParentImageSize) ||
 !S7pEbsOwnedPool(H->ChildImageBase,H->ChildImageSize) ||
 !S7pEbsOwnedPool(H->RuntimeDriverBase,H->RuntimeDriverSize) ||
 H->Frequency==0 || H->Frequency>1000000000ULL || H->FramebufferBase!=0x9C000000ULL ||
 H->FramebufferBytes!=0x12B6A00ULL || H->FramebufferStride!=11200 ||
 H->FramebufferWidth!=2800 || H->FramebufferHeight!=1752)return FALSE;
 if(!Range((UINTN)H->RuntimeArch,sizeof(*H->RuntimeArch),H->RuntimeDriverBase,H->RuntimeDriverBase+H->RuntimeDriverSize))return FALSE;
 Fn=(UINT64)(UINTN)H->Terminal;
 if((Fn&3)!=0 || !Range(Fn,4,H->ParentImageBase,H->ParentImageBase+H->ParentImageSize))return FALSE;
 if(!CounterPointer(H->CpuDisableCalls,S7P_EBS_CPU_BASE) ||
 !CounterPointer(H->TimerSetCalls,S7P_EBS_TIMER_BASE) ||
 !CounterPointer(H->TimerStopCalls,S7P_EBS_TIMER_BASE) ||
 !CounterPointer(H->TimerStopSuccess,S7P_EBS_TIMER_BASE) ||
 !CounterPointer(H->IrqEntries,S7P_EBS_TIMER_BASE) ||
 !CounterPointer(H->NotifyCalls,S7P_EBS_TIMER_BASE) ||
 !CounterPointer(H->TimerEffectivePeriod,S7P_EBS_TIMER_BASE))return FALSE;
 return TRUE;
}
STATIC BOOLEAN NormalAllowed(CONST EFI_MEMORY_DESCRIPTOR *D,UINT64 N){
 if(D->Type==EfiConventionalMemory)return S7pEbsOwnedPool(D->PhysicalStart,N);
 if(D->Type==EfiReservedMemoryType)return TRUE;
 if(S7pEbsOwnedPool(D->PhysicalStart,N))return TRUE;
 // Core merges adjacent same-type descriptors across the pool/stack edge.
 // Only existing BootServicesData may cover this continuous union; allocatable
 // and loader/runtime extents still use the unchanged stricter OwnedPool.
 if(D->Type==EfiBootServicesData &&
 (Range(D->PhysicalStart,N,S7P_EBS_POOL_BASE,0xCE000000) ||
  Range(D->PhysicalStart,N,0xCF000000,0xCF011000) ||
  Range(D->PhysicalStart,N,0xCF020000,0xCF030000)))return TRUE;
 if(D->Type==EfiBootServicesCode && Range(D->PhysicalStart,N,0xCE000000,0xCE700000))return TRUE;
 return FALSE;
}
STATIC BOOLEAN Covers(CONST EFI_MEMORY_DESCRIPTOR *D,UINT64 N,UINT64 B,UINT64 S){
 return Range(B,S,D->PhysicalStart,D->PhysicalStart+N);
}
BOOLEAN S7pEbsValidateMap(S7P_EBS_RECORD *R,CONST VOID *P,UINTN Bytes,UINTN Stride,UINT32 Ver,CONST S7P_EBS_HANDOFF *H){
 UINTN I,J,Count;UINT64 N,E,N2,E2;CONST UINT8 *B=P;EFI_MEMORY_DESCRIPTOR D,D2;S7P_EBS_MAP_SAMPLE *S;
 R->MapInvalidField=0;R->PoolViolation=0;R->OverlapViolation=0;R->SampleCount=0;
 R->ConventionalBytes=0;R->RuntimeBytes=0;R->LoaderBytes=0;R->BootServicesBytes=0;R->ReservedBytes=0;
 R->MapContainsChild=0;R->MapContainsParent=0;R->MapContainsBuffer=0;R->MapContainsRecord=0;R->MapContainsRuntimeDriver=0;
 R->DescriptorStrideVerified=0;Zero(R->Samples,sizeof(R->Samples));
 if(P==NULL || H==NULL || R->MapAllocationPages==0 ||
 R->MapAllocationPages>(S7P_EBS_MAP_MAX+4096)/EFI_PAGE_SIZE ||
 !S7pEbsOwnedPool(R->MapAllocationAddress,R->MapAllocationPages*EFI_PAGE_SIZE) || Bytes==0 || Bytes>S7P_EBS_MAP_MAX ||
 Stride<sizeof(D) || Stride>S7P_EBS_MAX_DESCRIPTOR_SIZE || (Stride&7)!=0 ||
 Bytes%Stride!=0 || Ver!=EFI_MEMORY_DESCRIPTOR_VERSION){R->MapInvalidField=1;return FALSE;}
 Count=Bytes/Stride;if(Count==0 || Count>S7P_EBS_DESCRIPTOR_LIMIT){R->MapInvalidField=2;return FALSE;}
 R->DescriptorCount=Count;R->DescriptorStrideVerified=1;
 for(I=0;I<Count;I++){
  Copy(&D,B+I*Stride,sizeof(D));
  if(D.Type>=EfiMaxMemoryType || D.NumberOfPages==0 ||
   D.NumberOfPages>MAX_UINT64/EFI_PAGE_SIZE || (D.PhysicalStart&EFI_PAGE_MASK)!=0 ||
   D.VirtualStart!=0 || (((D.Attribute&EFI_MEMORY_RUNTIME)!=0) !=
   (D.Type==EfiRuntimeServicesCode || D.Type==EfiRuntimeServicesData))){R->MapInvalidField=3;return FALSE;}
  N=D.NumberOfPages*EFI_PAGE_SIZE;
  if((D.Attribute&EFI_MEMORY_RUNTIME)!=0 && ((D.PhysicalStart|N)&0xFFFF)!=0){R->MapInvalidField=6;return FALSE;}
  if(N>MAX_UINT64-D.PhysicalStart){R->MapInvalidField=4;return FALSE;}E=D.PhysicalStart+N;
  if(!NormalAllowed(&D,N)){R->PoolViolation=I+1;return FALSE;}
  for(J=0;J<I;J++){
   Copy(&D2,B+J*Stride,sizeof(D2));N2=D2.NumberOfPages*EFI_PAGE_SIZE;E2=D2.PhysicalStart+N2;
   if(D.PhysicalStart<E2 && D2.PhysicalStart<E){R->OverlapViolation=I+1;return FALSE;}
  }
  if(D.Type==EfiConventionalMemory)R->ConventionalBytes+=N;
  if((D.Attribute&EFI_MEMORY_RUNTIME)!=0)R->RuntimeBytes+=N;
  if(D.Type==EfiLoaderCode || D.Type==EfiLoaderData)R->LoaderBytes+=N;
  if(D.Type==EfiBootServicesCode || D.Type==EfiBootServicesData)R->BootServicesBytes+=N;
  if(D.Type==EfiReservedMemoryType)R->ReservedBytes+=N;
  if(D.Type==EfiLoaderCode && Covers(&D,N,H->ChildImageBase,H->ChildImageSize))R->MapContainsChild=1;
  if(D.Type==EfiBootServicesCode && Covers(&D,N,H->ParentImageBase,H->ParentImageSize))R->MapContainsParent=1;
  if(D.Type==EfiLoaderData && Covers(&D,N,R->MapAllocationAddress,R->MapAllocationPages*EFI_PAGE_SIZE))R->MapContainsBuffer=1;
  if(D.Type==EfiBootServicesData && Covers(&D,N,S7P_EBS_RECORD_ADDRESS,S7P_EBS_RECORD_SIZE))R->MapContainsRecord=1;
  if(D.Type==EfiRuntimeServicesCode && (D.Attribute&EFI_MEMORY_RUNTIME)!=0 && Covers(&D,N,H->RuntimeDriverBase,H->RuntimeDriverSize))R->MapContainsRuntimeDriver=1;
  if(I<S7P_EBS_SAMPLE_COUNT){S=&R->Samples[I];S->Type=D.Type;S->PhysicalStart=D.PhysicalStart;S->VirtualStart=D.VirtualStart;S->NumberOfPages=D.NumberOfPages;S->Attribute=D.Attribute;S->OriginalIndex=I;R->SampleCount++;}
 }
 R->MapCrc=S7pEbsCrc32(P,Bytes,Bytes,0);
 if(!R->MapContainsChild || !R->MapContainsParent || !R->MapContainsBuffer || !R->MapContainsRecord || !R->MapContainsRuntimeDriver){R->MapInvalidField=5;return FALSE;}
 return TRUE;
}
