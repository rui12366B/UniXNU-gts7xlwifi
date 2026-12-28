/** Stage6f-v3 private DXE Core adapter for one armed native application.
  No public service is replaced; no loaded entry pointer is patched.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_CORE_OWNED_RETURN_H
#define S7P_CORE_OWNED_RETURN_H

#include "S7pOwnedEntry.h"

#define S7P_CORE_RETURN_POOL_BEGIN 0xC0000000ULL
#define S7P_CORE_RETURN_POOL_END   0xCDFC0000ULL
#define S7P_CORE_RETURN_ALL_FLAGS  0x3FFULL
#define S7P_CORE_RETURN_BAD_ARM    0x100ULL
#define S7P_CORE_RETURN_BAD_COMPLETION 0x101ULL

// These are private Core-owned objects. No post-return error path blindly
// writes the fixed telemetry page. The assembly hold also retains reason and
// original status in GPRs; its DAIF sample is AFTER this guard's masking.
STATIC volatile UINT64 mS7pCoreReturnArmed;
STATIC volatile UINT64 mS7pCoreReturnCompleted;
STATIC volatile UINTN  mS7pCoreReturnImage;
STATIC volatile UINTN  mS7pCoreReturnEntry;
STATIC volatile UINT64 mS7pCoreReturnState;
STATIC volatile UINT64 mS7pCoreReturnHaltReason;
STATIC volatile UINT64 mS7pCoreReturnHaltStatus;

STATIC NORETURN VOID
S7pCoreOwnedHold (
  IN UINT64 Reason,
  IN EFI_STATUS Status
  )
{
  // The caller has entered firmware through its ABI. Publish only private
  // Core-owned BSS, not CF02F000 or MMIO, after masking every DAIF bit.
#if defined (S7P_CORE_RETURN_HOST_TEST)
  S7pCoreHostMaskAll ();
#elif defined (__aarch64__)
  __asm__ __volatile__ ("msr daifset, #15\n\tisb" ::: "memory");
#else
#error This isolated Core return adapter is AArch64 only.
#endif
  mS7pCoreReturnHaltReason = Reason;
  mS7pCoreReturnHaltStatus = Status;
  mS7pCoreReturnState = 3;
  S7pOwnedEntryHold (Reason, Status);
}

STATIC BOOLEAN
S7pCoreOwnedRecordMatch (
  IN LOADED_IMAGE_PRIVATE_DATA *Image,
  IN EFI_HANDLE ImageHandle,
  IN volatile S7P_OWNED_ENTRY_RECORD *R
  )
{
  UINT64 Base;
  UINT64 Bytes;
  UINT64 Entry;

  // All ordinary drivers, emulated images and non-native images retain the
  // original Core call. The fixed page is used only by the native application
  // route after the platform has reserved and mapped it.
  if ((Image->ImageContext.ImageType != EFI_IMAGE_SUBSYSTEM_EFI_APPLICATION) ||
      (Image->Type != EFI_IMAGE_SUBSYSTEM_EFI_APPLICATION) ||
      (Image->Machine != EFI_IMAGE_MACHINE_AARCH64) ||
      (Image->PeCoffEmu != NULL)) {
    return FALSE;
  }

  if ((R->Magic != S7P_OWNED_ENTRY_MAGIC) ||
      (R->State != S7pOwnedArmed) ||
      (R->ImageHandle != (UINTN)ImageHandle)) {
    return FALSE;
  }

  Base  = (UINTN)Image->Info.ImageBase;
  Bytes = Image->Info.ImageSize;
  Entry = (UINTN)Image->EntryPoint;
  if ((R->Version != S7P_OWNED_ENTRY_VERSION) ||
      (R->Size != S7P_OWNED_ENTRY_BYTES) ||
      (mS7pCoreReturnArmed != 0) || (mS7pCoreReturnCompleted != 0) ||
      (R->EntryPoint != Entry) ||
      (R->SystemTable != (UINTN)Image->Info.SystemTable) ||
      (R->BoundaryKind != S7pOwnedImageEntryBoundary) ||
      (R->ExpectedSpEl0 != S7P_OWNED_ENTRY_STACK_TOP) ||
      ((R->ExpectedVbar & 0x7FFULL) != 0) ||
      (R->ExpectedVbar < S7P_CORE_RETURN_POOL_BEGIN) ||
      (R->ExpectedVbar > S7P_CORE_RETURN_POOL_END - 0x800ULL) ||
      (Base < S7P_CORE_RETURN_POOL_BEGIN) ||
      (Base >= S7P_CORE_RETURN_POOL_END) ||
      (Bytes == 0) || (Bytes > S7P_CORE_RETURN_POOL_END - Base) ||
      (Entry < Base) || (Entry >= Base + Bytes) ||
      ((R->ExpectedVbar < Base + Bytes) &&
       (Base < R->ExpectedVbar + 0x800ULL)) ||
      (Image->Info.ImageCodeType != EfiLoaderCode) ||
      (Image->Info.ImageDataType != EfiLoaderData) ||
      (R->Flags != 0) || (R->DifferenceMask != 0) ||
      (R->FailureCode != 0) || (R->CallReturned != 0) ||
      (R->RestoreAttempted != 0) || (R->RestoreVerified != 0)) {
    // A malformed record that claims the current image is not an unarmed
    // ordinary image. It cannot silently bypass the containment boundary.
    S7pCoreOwnedHold (S7P_CORE_RETURN_BAD_ARM, 0);
  }

  return TRUE;
}

STATIC BOOLEAN
S7pCoreOwnedMatch (
  IN LOADED_IMAGE_PRIVATE_DATA *Image,
  IN EFI_HANDLE ImageHandle
  )
{
  return S7pCoreOwnedRecordMatch (
           Image, ImageHandle,
           (volatile S7P_OWNED_ENTRY_RECORD *)(UINTN)S7P_OWNED_ENTRY_ADDRESS);
}

STATIC EFI_STATUS
S7pCoreOwnedInvokeRecord (
  IN LOADED_IMAGE_PRIVATE_DATA *Image,
  IN EFI_HANDLE ImageHandle,
  IN volatile S7P_OWNED_ENTRY_RECORD *R
  )
{
  EFI_STATUS Status;

  mS7pCoreReturnImage     = (UINTN)ImageHandle;
  mS7pCoreReturnEntry     = (UINTN)Image->EntryPoint;
  mS7pCoreReturnCompleted = 0;
  mS7pCoreReturnState     = 1;
  mS7pCoreReturnArmed     = 1;
  Status = S7pOwnedEntryCall (Image->EntryPoint, ImageHandle,
                             Image->Info.SystemTable);
  // Assembly must not return at all for a changed translation/EL/SP/CPACR
  // state. Only its admitted, recovered normal-return route reaches here.
  if ((R->Magic != S7P_OWNED_ENTRY_MAGIC) ||
      (R->Version != S7P_OWNED_ENTRY_VERSION) ||
      (R->Size != S7P_OWNED_ENTRY_BYTES) ||
      (R->State != S7pOwnedComplete) ||
      (R->EntryPoint != mS7pCoreReturnEntry) ||
      (R->ImageHandle != mS7pCoreReturnImage) ||
      (R->SystemTable != (UINTN)Image->Info.SystemTable) ||
      (R->BoundaryKind != S7pOwnedImageEntryBoundary) ||
      (R->Flags != S7P_CORE_RETURN_ALL_FLAGS) ||
      (R->DifferenceMask != 0) || (R->FailureCode != 0) ||
      (R->CallReturned != 1) || (R->RestoreAttempted != 1) ||
      (R->RestoreVerified != 1) || (R->OriginalStatus != Status)) {
    S7pCoreOwnedHold (S7P_CORE_RETURN_BAD_COMPLETION, Status);
  }

  // CoreExit can now use its original TPL/Exit/LongJump/unload flow. Keep
  // Completed as evidence of the single call; this target does not re-arm.
  mS7pCoreReturnCompleted = 1;
  mS7pCoreReturnArmed = 0;
  mS7pCoreReturnState = 2;
  return Status;
}

STATIC EFI_STATUS
S7pCoreOwnedInvoke (
  IN LOADED_IMAGE_PRIVATE_DATA *Image,
  IN EFI_HANDLE ImageHandle
  )
{
  return S7pCoreOwnedInvokeRecord (
           Image, ImageHandle,
           (volatile S7P_OWNED_ENTRY_RECORD *)(UINTN)S7P_OWNED_ENTRY_ADDRESS);
}

STATIC VOID
S7pCoreOwnedExitGuard (
  IN EFI_HANDLE ImageHandle,
  IN EFI_STATUS Status
  )
{
  // This is the FIRST statement in CoreExit, before CoreRaiseTpl/allocation.
  // Explicit Exit bypasses the normal-return epilogue and is unsupported by
  // this experiment. Do not dereference the shared record or restore MMU.
  if ((mS7pCoreReturnArmed != 0) &&
      (mS7pCoreReturnCompleted == 0) &&
      (mS7pCoreReturnImage == (UINTN)ImageHandle)) {
    S7pCoreOwnedHold (S7pOwnedExplicitExitHold, Status);
  }
}

STATIC VOID
S7pCoreOwnedJumpGuard (
  IN EFI_HANDLE ImageHandle,
  IN EFI_STATUS Status
  )
{
  // Defense immediately following a nonzero SetJump, before Core cleanup.
  // Do not mistake another nested image's exit for the armed target's exit.
  if ((mS7pCoreReturnArmed != 0) &&
      (mS7pCoreReturnCompleted == 0) &&
      (mS7pCoreReturnImage == (UINTN)ImageHandle)) {
    S7pCoreOwnedHold (S7pOwnedUncompletedJumpHold, Status);
  }
}
#endif
