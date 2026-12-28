/** Isolated normal EFI-application entry return containment candidate.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_OWNED_ENTRY_H
#define S7P_OWNED_ENTRY_H
#include <Uefi.h>
#include <Library/BaseLib.h>

#define S7P_OWNED_ENTRY_ADDRESS 0xCF02F000ULL
#define S7P_OWNED_ENTRY_BYTES 4096U
#define S7P_OWNED_ENTRY_MAGIC 0x314E524550375354ULL
#define S7P_OWNED_ENTRY_STACK_TOP 0xCF02E000ULL
#define S7P_OWNED_ENTRY_VERSION 1ULL

enum { S7pOwnedEmpty=0, S7pOwnedArmed=1, S7pOwnedCalling=2,
 S7pOwnedReturnCaptured=3, S7pOwnedRestoring=4, S7pOwnedComplete=5,
 S7pOwnedPreRejected=0xF0, S7pOwnedControlMismatch=0xF1,
 S7pOwnedRestoreFailed=0xF2 };
enum { S7pOwnedImageEntryBoundary=1 };
enum { S7pOwnedExplicitExitHold=1, S7pOwnedUncompletedJumpHold=2 };
enum { S7pOwnedFailArm=1, S7pOwnedFailEl=2, S7pOwnedFailSpSel=3,
 S7pOwnedFailDaif=4, S7pOwnedFailVbar=5, S7pOwnedFailSpEl0=6,
 S7pOwnedFailStack=7, S7pOwnedFailControls=8,
 S7pOwnedFailReadback=9 };
#define S7P_OWNED_F_PRE_CAPTURED 0x001ULL
#define S7P_OWNED_F_PRE_ADMITTED 0x002ULL
// Committed immediately before BLR; a pending record alone does not prove
// that the target executed. CallReturned is set only by the real epilogue.
#define S7P_OWNED_F_CALL_READY 0x004ULL
#define S7P_OWNED_F_RETURN_CAPTURED 0x008ULL
#define S7P_OWNED_F_TRANSLATION_REGS_MATCH 0x010ULL
#define S7P_OWNED_F_NONOWNED_REGS_MATCH 0x020ULL
#define S7P_OWNED_F_RESTORE_ATTEMPTED 0x040ULL
#define S7P_OWNED_F_RESTORE_VERIFIED 0x080ULL
#define S7P_OWNED_F_STATUS_PRESERVED 0x100ULL
#define S7P_OWNED_F_CACHE_PUBLISHED 0x200ULL
#define S7P_OWNED_DIFF_EL (1ULL<<0)
#define S7P_OWNED_DIFF_SPSEL (1ULL<<1)
#define S7P_OWNED_DIFF_SP (1ULL<<2)
#define S7P_OWNED_DIFF_SCTLR (1ULL<<3)
#define S7P_OWNED_DIFF_TCR (1ULL<<4)
#define S7P_OWNED_DIFF_TTBR0 (1ULL<<5)
#define S7P_OWNED_DIFF_TTBR1 (1ULL<<6)
#define S7P_OWNED_DIFF_MAIR (1ULL<<7)
#define S7P_OWNED_DIFF_CPACR (1ULL<<8)
#define S7P_OWNED_DIFF_CNTKCTL (1ULL<<9)

typedef struct {
 UINT64 Daif,Vbar,SpEl0,CurrentSp,Sctlr,Tcr,Ttbr0,Ttbr1;
 UINT64 Mair,Cpacr,SpSel,CurrentEl,Cntkctl,ValidMask,Reserved[2];
} S7P_OWNED_SNAPSHOT;
typedef struct {
 UINT64 Magic,Version,Size,State,Flags,DifferenceMask,FailureCode;
 UINT64 EntryPoint,ImageHandle,SystemTable,OriginalStatus,CallReturned;
 UINT64 RestoreAttempted,RestoreVerified,PublishCount,CacheLineBytes;
 UINT64 FrameSp,BoundaryKind,RawReturnDaif,ExpectedVbar,ExpectedSpEl0;
 UINT64 ReservedHeader[11];
 S7P_OWNED_SNAPSHOT Before,Returned,Restored;
 UINT8 ReservedTail[3456];
} S7P_OWNED_ENTRY_RECORD;
STATIC_ASSERT(sizeof(S7P_OWNED_SNAPSHOT)==128,"snapshot ABI");
STATIC_ASSERT(OFFSET_OF(S7P_OWNED_ENTRY_RECORD,Before)==256,"before ABI");
STATIC_ASSERT(OFFSET_OF(S7P_OWNED_ENTRY_RECORD,Returned)==384,"returned ABI");
STATIC_ASSERT(OFFSET_OF(S7P_OWNED_ENTRY_RECORD,Restored)==512,"restored ABI");
STATIC_ASSERT(sizeof(S7P_OWNED_ENTRY_RECORD)==4096,"record ABI");

// Parent clears the whole page, then writes Magic/Version/Size/State=Armed,
// EntryPoint/ImageHandle/SystemTable/BoundaryKind/ExpectedVbar/ExpectedSpEl0.
// Core must independently match the exact owned application (subsystem10).
// No target pointer is patched. This invokes the original entry exactly once.
EFI_STATUS EFIAPI S7pOwnedEntryCall(EFI_IMAGE_ENTRY_POINT Entry,
 EFI_HANDLE ImageHandle,EFI_SYSTEM_TABLE *SystemTable);

// Explicit Exit and an uncompleted long jump cannot run the normal epilogue.
// This helper masks DAIF and halts using registers only. The Calling record
// remains pending. GPR x15=Reason, x16=rawDAIF, x17=original Status.
NORETURN VOID EFIAPI S7pOwnedEntryHold(UINT64 Reason,EFI_STATUS Status);
#endif
