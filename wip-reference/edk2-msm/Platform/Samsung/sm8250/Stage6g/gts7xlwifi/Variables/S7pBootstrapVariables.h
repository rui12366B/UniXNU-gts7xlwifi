/** Private, read-only pre-EBS variable bootstrap; not VariableArch readiness.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_BOOTSTRAP_VARIABLES_H
#define S7P_BOOTSTRAP_VARIABLES_H
#include <Uefi.h>
#define S7P_VAR_FILE_GUID {0x7ebf6baf,0x6b2f,0x4430,{0xa9,0x60,0x25,0x70,0x9c,0x06,0x6f,0x01}}
#define S7P_VAR_PRIVATE_GUID {0x665dc40a,0x0951,0x4536,{0xb6,0x4c,0xa9,0xc8,0x71,0x63,0x6f,0x02}}
#define S7P_VAR_MAGIC 0x3142565250375354ULL
#define S7P_VAR_ATTRIBUTES (EFI_VARIABLE_BOOTSERVICE_ACCESS|EFI_VARIABLE_RUNTIME_ACCESS)
#define S7P_VAR_COUNT 4U
#define S7P_VAR_RECORD_BYTES 4096U
// Event record captures an actual caller and returned status, not inferred calls.
typedef struct {
 UINT64 Sequence,Operation,CallerPc,Status,InputBytes,OutputBytes,Attributes,Value;
 EFI_GUID Guid;CHAR16 Name[24];UINT64 GuidAddress,NameAddress;
} S7P_VAR_CALL;
STATIC_ASSERT(sizeof(S7P_VAR_CALL)==144,"variable call ABI");
typedef struct {
 UINT64 Magic,Version,Size,State,Installed,InstallStatus,PrivateHandle;
 UINT64 ImageHandle,ImageBase,ImageSize,ImageCodeType,ImageDataType;
 UINT64 RuntimeTable,RuntimeTableCrc,GetPointer,NextPointer,SetPointer,QueryPointer;
 UINT64 PreviousGet,PreviousNext,PreviousSet,PreviousQuery;
 UINT64 GetCalls,NextCalls,SetCalls,QueryCalls,CallCount,LastCaller[4];
 UINT64 StandardArchInstalled,WriteArchInstalled,NonVolatileWrites,WriteSuccesses;
 UINT64 BeforeEbsEvents,CleanupStatus;
 UINT64 ReservedHeader[64-37];
 S7P_VAR_CALL Calls[16];
 UINT8 ReservedTail[1280];
} S7P_VAR_RECORD;
STATIC_ASSERT(OFFSET_OF(S7P_VAR_RECORD,Calls)==512,"variable header ABI");
STATIC_ASSERT(sizeof(S7P_VAR_RECORD)==4096,"variable record ABI");
typedef struct {UINT64 Revision,Size;CONST S7P_VAR_RECORD *Record;} S7P_VAR_PRIVATE;
// Pure immutable own-store model. No allocations, hardware or firmware calls.
BOOLEAN S7pVarDescribeKnown(CONST CHAR16 *Name,CONST EFI_GUID *Guid,CHAR16 *OutName,EFI_GUID *OutGuid);
EFI_STATUS EFIAPI S7pVarRead(CHAR16 *Name,EFI_GUID *Guid,UINT32 *Attributes,UINTN *Bytes,VOID *Data);
EFI_STATUS EFIAPI S7pVarNext(UINTN *NameBytes,CHAR16 *Name,EFI_GUID *Guid);
EFI_STATUS EFIAPI S7pVarSet(CHAR16 *Name,EFI_GUID *Guid,UINT32 Attributes,UINTN Bytes,VOID *Data);
EFI_STATUS EFIAPI S7pVarQuery(UINT32 Attributes,UINT64 *Maximum,UINT64 *Remaining,UINT64 *MaxVariable);
#endif
