/** Exact immutable state of the new experimental UEFI, never Samsung NVRAM.
  No PK is enrolled and this payload does not authenticate boot images.
  This read model is not an authenticated variable implementation.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pBootstrapVariables.h"
#include <Guid/GlobalVariable.h>
STATIC CONST EFI_GUID mGlobal=EFI_GLOBAL_VARIABLE;
typedef struct {CHAR16 Name[16];UINT8 Value;} ITEM;
STATIC CONST ITEM mItems[S7P_VAR_COUNT]={
 {L"AuditMode",0},{L"DeployedMode",0},{L"SecureBoot",0},{L"SetupMode",1}};
STATIC BOOLEAN GuidEqual(CONST EFI_GUID *A,CONST EFI_GUID *B){
 CONST UINT8 *X=(CONST VOID *)A,*Y=(CONST VOID *)B;UINTN I;
 for(I=0;I<sizeof(*A);I++){if(X[I]!=Y[I])return FALSE;}
 return TRUE;
}
STATIC UINTN NameBytes(CONST CHAR16 *N){UINTN I=0;while(N[I]!=0)I++;return (I+1)*sizeof(CHAR16);}
STATIC BOOLEAN Same(CONST CHAR16 *A,CONST CHAR16 *B){
 UINTN I;for(I=0;I<16;I++){if(A[I]!=B[I])return FALSE;if(A[I]==0)return TRUE;}return FALSE;
}
STATIC INTN Find(CONST CHAR16 *N,CONST EFI_GUID *G){
 UINTN I;if(!GuidEqual(G,&mGlobal))return -1;
 for(I=0;I<S7P_VAR_COUNT;I++){if(Same(N,mItems[I].Name))return (INTN)I;}
 return -1;
}
// Copy only canonical immutable metadata after a real operation has proved
// that the input identifies an existing item; never scan an unknown raw name.
BOOLEAN S7pVarDescribeKnown(CONST CHAR16 *Name,CONST EFI_GUID *Guid,CHAR16 *OutName,EFI_GUID *OutGuid){
 INTN K;UINTN I;
 if(Name==NULL||Guid==NULL||OutName==NULL||OutGuid==NULL)return FALSE;
 K=Find(Name,Guid);if(K<0)return FALSE;
 for(I=0;I<16;I++){OutName[I]=mItems[K].Name[I];if(OutName[I]==0)break;}
 for(I=0;I<sizeof(*OutGuid);I++)((UINT8 *)OutGuid)[I]=((CONST UINT8 *)&mGlobal)[I];
 return TRUE;
}
EFI_STATUS EFIAPI S7pVarRead(CHAR16 *Name,EFI_GUID *Guid,UINT32 *Attributes,UINTN *Bytes,VOID *Data){
 INTN I;
 if(Name==NULL||Guid==NULL||Bytes==NULL)return EFI_INVALID_PARAMETER;
 if(Name[0]==0)return EFI_NOT_FOUND;
 I=Find(Name,Guid);if(I<0)return EFI_NOT_FOUND;
 if(*Bytes<1){*Bytes=1;if(Attributes!=NULL)*Attributes=S7P_VAR_ATTRIBUTES;return EFI_BUFFER_TOO_SMALL;}
 if(Data==NULL)return EFI_INVALID_PARAMETER;
 *(UINT8 *)Data=mItems[I].Value;*Bytes=1;if(Attributes!=NULL)*Attributes=S7P_VAR_ATTRIBUTES;return EFI_SUCCESS;
}
EFI_STATUS EFIAPI S7pVarNext(UINTN *Bytes,CHAR16 *Name,EFI_GUID *Guid){
 UINTN I,Cap,Need,Next;INTN Current;BOOLEAN Terminated=FALSE;
 if(Bytes==NULL||Name==NULL||Guid==NULL)return EFI_INVALID_PARAMETER;
 Cap=*Bytes/sizeof(CHAR16);if(Cap==0)return EFI_INVALID_PARAMETER;
 // Every existing name is <16 CHAR16s. A nonterminated/longer input cannot
 // identify a variable in this immutable model, and must be rejected.
 for(I=0;I<Cap&&I<16;I++)if(Name[I]==0){Terminated=TRUE;break;}
 if(!Terminated)return EFI_INVALID_PARAMETER;
 if(Name[0]==0)Next=0;
 else {Current=Find(Name,Guid);if(Current<0)return EFI_INVALID_PARAMETER;Next=(UINTN)Current+1;}
 if(Next>=S7P_VAR_COUNT)return EFI_NOT_FOUND;
 Need=NameBytes(mItems[Next].Name);
 if(*Bytes<Need){*Bytes=Need;return EFI_BUFFER_TOO_SMALL;}
 for(I=0;I<Need/sizeof(CHAR16);I++)Name[I]=mItems[Next].Name[I];
 // byte copy avoids assuming the caller's GUID has native alignment.
 for(I=0;I<sizeof(*Guid);I++)((UINT8 *)Guid)[I]=((CONST UINT8 *)&mGlobal)[I];
 *Bytes=Need;return EFI_SUCCESS;
}
STATIC EFI_STATUS AttributeStatus(UINT32 A){
 if((A&~0xFFU)!=0)return EFI_INVALID_PARAMETER;
 if((A&EFI_VARIABLE_RUNTIME_ACCESS)!=0&&(A&EFI_VARIABLE_BOOTSERVICE_ACCESS)==0)return EFI_INVALID_PARAMETER;
 if((A&EFI_VARIABLE_HARDWARE_ERROR_RECORD)!=0&&(A&EFI_VARIABLE_NON_VOLATILE)==0)return EFI_INVALID_PARAMETER;
 if((A&EFI_VARIABLE_AUTHENTICATED_WRITE_ACCESS)!=0)return EFI_UNSUPPORTED;
 if((A&0x80U)!=0&&(A&EFI_VARIABLE_TIME_BASED_AUTHENTICATED_WRITE_ACCESS)!=0)return EFI_INVALID_PARAMETER;
 return EFI_SUCCESS;
}
EFI_STATUS EFIAPI S7pVarSet(CHAR16 *Name,EFI_GUID *Guid,UINT32 Attributes,UINTN Bytes,VOID *Data){
 EFI_STATUS S;
 if(Name==NULL||Guid==NULL||Name[0]==0||(Bytes!=0&&Data==NULL))return EFI_INVALID_PARAMETER;
 S=AttributeStatus(Attributes);if(EFI_ERROR(S))return S;
 // Values describe immutable firmware policy initialized before target entry.
 if(Find(Name,Guid)>=0){
  if((Attributes&(EFI_VARIABLE_BOOTSERVICE_ACCESS|EFI_VARIABLE_RUNTIME_ACCESS))!=0&&
   (Attributes&~EFI_VARIABLE_APPEND_WRITE)!=S7P_VAR_ATTRIBUTES)return EFI_INVALID_PARAMETER;
  return EFI_WRITE_PROTECTED;
 }
 // No volatile store, NV transport, authentication or enrollment is supplied.
 // The standard VariableArch/WriteArch protocols must remain absent.
 return EFI_UNSUPPORTED;
}
EFI_STATUS EFIAPI S7pVarQuery(UINT32 A,UINT64 *Max,UINT64 *Remaining,UINT64 *MaxVariable){
 EFI_STATUS S;
 if(Max==NULL||Remaining==NULL||MaxVariable==NULL)return EFI_INVALID_PARAMETER;
 A&=~EFI_VARIABLE_APPEND_WRITE;if(A==0)return EFI_INVALID_PARAMETER;
 if((A&~0xFFU)!=0)return EFI_UNSUPPORTED;
 S=AttributeStatus(A);if(EFI_ERROR(S))return S;
 if(A==EFI_VARIABLE_NON_VOLATILE)return EFI_INVALID_PARAMETER;
 // No writable capacity exists to measure. Preserve output sentinels.
 return EFI_UNSUPPORTED;
}
