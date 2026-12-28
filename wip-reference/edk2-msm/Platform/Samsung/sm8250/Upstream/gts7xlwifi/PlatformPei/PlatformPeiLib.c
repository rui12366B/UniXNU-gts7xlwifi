/** Derived config ABI from Qualcomm SM8250 PlatformPeiLib. Not an RPC shim.
 * Unknown board settings / SerialPort library return errors, never fake success.
 * No donor fixed-address Information Block is advertised.
 * SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "PlatformPeiLibInternal.h"
#define MAX_LIBS 16
typedef struct { CHAR8 Name[64]; UINT32 Version; VOID *Interface; } SLOT;
STATIC SLOT mLibs[MAX_LIBS];
STATIC EFI_STATUS MemName (CHAR8 *N, ARM_MEMORY_REGION_DESCRIPTOR_EX *D) {
  if (N==NULL || D==NULL) return EFI_INVALID_PARAMETER;
  return LocateMemoryMapAreaByName(N,D);
}
STATIC EFI_STATUS MemAddress (UINT64 B, ARM_MEMORY_REGION_DESCRIPTOR_EX *D) {
  if (D==NULL) return EFI_INVALID_PARAMETER;
  return LocateMemoryMapAreaByAddress(B,D);
}
STATIC EFI_STATUS String (CHAR8 *K, CHAR8 *V, UINTN *S) {
  if (K==NULL || S==NULL) return EFI_INVALID_PARAMETER;
  // LA is the inherited Qualcomm firmware configuration ABI selector, not the OS.
  if (AsciiStriCmp(K,"OsTypeString")) return EFI_NOT_FOUND;
  if (*S<3 || V==NULL) { *S=3; return EFI_BUFFER_TOO_SMALL; }
  V[0]='L'; V[1]='A'; V[2]=0; *S=3; return EFI_SUCCESS;
}
STATIC EFI_STATUS Value64 (CHAR8 *K, UINT64 *V) {
  if (K==NULL || V==NULL) return EFI_INVALID_PARAMETER;
  if (!AsciiStriCmp(K,"MaxCoreCnt") || !AsciiStriCmp(K,"NumCpus")) *V=8;
  else if (!AsciiStriCmp(K,"EarlyInitCoreCnt") || !AsciiStriCmp(K,"NumActiveCores")) *V=1;
  else if (!AsciiStriCmp(K,"AllowNonPersistentVarsInRetail")) *V=1;
  else if (!AsciiStriCmp(K,"EnableUfsIOC")) *V=0;
  // Actual Samsung DT /soc/qcom,msm-imem@146bf000 and captured XBL config.
  else if (!AsciiStriCmp(K,"SharedIMEMBaseAddr")) *V=0x146BF000;
  else return EFI_NOT_FOUND;
  return EFI_SUCCESS;
}
STATIC EFI_STATUS Value32 (CHAR8 *K, UINT32 *V) {
  UINT64 X; EFI_STATUS S;
  if (V==NULL) return EFI_INVALID_PARAMETER;
  S=Value64(K,&X); if (!EFI_ERROR(S)) *V=(UINT32)X; return S;
}
STATIC UefiCfgLibType mCfg={0x10002,MemName,String,Value32,Value64,MemAddress};
STATIC EFI_STATUS Install (CHAR8 *N, UINT32 V, VOID *P) {
  UINTN I, Empty=MAX_LIBS, L;
  if (N==NULL || P==NULL) return EFI_INVALID_PARAMETER;
  L=AsciiStrnLenS(N,64); if (L==0 || L==64) return EFI_INVALID_PARAMETER;
  if (!AsciiStriCmp(N,"UEFI Config Lib") || !AsciiStriCmp(N,"SerialPort Lib")) return EFI_ACCESS_DENIED;
  for (I=0;I<MAX_LIBS;I++) {
    if (mLibs[I].Interface==NULL) { if (Empty==MAX_LIBS) Empty=I; continue; }
    if (!AsciiStriCmp(N,mLibs[I].Name)) return EFI_ALREADY_STARTED;
  }
  if (Empty==MAX_LIBS) return EFI_OUT_OF_RESOURCES;
  CopyMem(mLibs[Empty].Name,N,L+1); mLibs[Empty].Version=V;
  mLibs[Empty].Interface=P; return EFI_SUCCESS;
}
STATIC EFI_STATUS Load (CHAR8 *N, UINT32 V, VOID **P) {
  UINTN I;
  if (N==NULL || P==NULL) return EFI_INVALID_PARAMETER;
  *P=NULL;
  if (!AsciiStriCmp(N,"UEFI Config Lib")) {
    if (V>mCfg.LibVersion) return EFI_UNSUPPORTED;
    *P=&mCfg; return EFI_SUCCESS;
  }
  if (!AsciiStriCmp(N,"SerialPort Lib")) return EFI_UNSUPPORTED;
  for (I=0;I<MAX_LIBS;I++) if (mLibs[I].Interface && !AsciiStriCmp(N,mLibs[I].Name)) {
    if (V>mLibs[I].Version) return EFI_UNSUPPORTED;
    *P=mLibs[I].Interface; return EFI_SUCCESS;
  }
  return EFI_NOT_FOUND;
}
STATIC ShLibLoaderType mShared={0x10001,Install,Load};
EFI_STATUS EFIAPI PlatformPeim (VOID) {
  EFI_GUID G=EFI_SHIM_LIBRARY_GUID; UINTN Pointer=(UINTN)&mShared;
  BuildFvHob(FixedPcdGet64(PcdFvBaseAddress),FixedPcdGet32(PcdFvSize));
  if (BuildGuidDataHob(&G,&Pointer,sizeof(Pointer))==NULL) return EFI_OUT_OF_RESOURCES;
  return EFI_SUCCESS;
}
