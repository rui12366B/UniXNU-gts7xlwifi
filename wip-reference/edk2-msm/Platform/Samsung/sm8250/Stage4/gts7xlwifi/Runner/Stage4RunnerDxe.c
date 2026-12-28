/** @file
  Bounded hardware-read preflight; never enables IRQs or returns to absent BDS.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage4Common.h"
#include "Stage4IccPolicy.h"
#include "S7pGuard.h"
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/DevicePath.h>

STATIC EFI_GUID mGopFile = {0x3db0addd,0x2a4d,0x4e73,{0xb2,0x15,0x50,0x01,0xc6,0xd3,0x20,0xa9}};
STATIC EFI_GUID mHandoff = {0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b}};
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *mGop;

STATIC EFI_STATUS PrepareGop (EFI_HANDLE Parent, EFI_HANDLE *Controller)
{
  EFI_LOADED_IMAGE_PROTOCOL *Self, *Loaded;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  EFI_DEVICE_PATH_PROTOCOL *ParentPath, *Path;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH Node;
  EFI_HANDLE Image = NULL, Drivers[2], *Handles;
  EFI_GUID *LoadedFile;
  EFI_STATUS Status;
  UINTN Count;
  volatile S7P_STAGE4_RECORD *R = Stage4Record ();
  Status = gBS->HandleProtocol (Parent, &gEfiLoadedImageProtocolGuid, (VOID **)&Self);
  if (EFI_ERROR (Status) || Self == NULL) { return EFI_NOT_FOUND; }
  Status = gBS->HandleProtocol (Self->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR (Status) || Fv == NULL) { return EFI_NOT_FOUND; }
  Status = gBS->HandleProtocol (Self->DeviceHandle, &gEfiDevicePathProtocolGuid, (VOID **)&ParentPath);
  if (EFI_ERROR (Status) || !IsDevicePathValid (ParentPath, 4096)) { return EFI_COMPROMISED_DATA; }
  R->FvHandle = (UINTN)Self->DeviceHandle;
  EfiInitializeFwVolDevicepathNode (&Node, &mGopFile);
  Path = AppendDevicePathNode (ParentPath, (EFI_DEVICE_PATH_PROTOCOL *)&Node);
  if (Path == NULL) { return EFI_OUT_OF_RESOURCES; }
  Stage4Publish (S4_GOP_LOAD, EFI_SUCCESS);
  Status = gBS->LoadImage (FALSE, Parent, Path, NULL, 0, &Image);
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if (Image != NULL) { gBS->UnloadImage (Image); }
    return Status;
  }
  Status = gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status)) {
    if (Loaded == NULL || !IsDevicePathValid (Loaded->FilePath,
      sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH) + END_DEVICE_PATH_LENGTH)) {
      Status = EFI_COMPROMISED_DATA;
    } else {
      LoadedFile = EfiGetNameGuidFromFwVolDevicePathNode (
        (CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Loaded->FilePath);
      if (Loaded->ParentHandle != Parent || Loaded->DeviceHandle != Self->DeviceHandle ||
          LoadedFile == NULL || !CompareGuid (LoadedFile, &mGopFile) ||
          !IsDevicePathEnd (NextDevicePathNode (Loaded->FilePath)) ||
          Loaded->ImageCodeType != EfiBootServicesCode) { Status = EFI_COMPROMISED_DATA; }
    }
  }
  if (EFI_ERROR (Status)) { gBS->UnloadImage (Image); return Status; }
  Status = gBS->StartImage (Image, NULL, NULL);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateHandleBuffer (ByProtocol, &mHandoff, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { return Status; }
  if (Count != 1) { FreePool (Handles); return EFI_COMPROMISED_DATA; }
  *Controller = Handles[0]; FreePool (Handles);
  Status = gBS->HandleProtocol (*Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&mGop);
  if (EFI_ERROR (Status) || mGop == NULL) {
    Drivers[0] = Image; Drivers[1] = NULL;
    // Priority list, not an allow-list: this independent FV has only the GOP binding.
    gBS->ConnectController (*Controller, Drivers, NULL, FALSE);
    mGop = NULL;
    Status = gBS->HandleProtocol (*Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&mGop);
  }
  if (EFI_ERROR (Status)) { return Status; }
  return Stage4ValidateGop (mGop);
}

STATIC EFI_STATUS Probe (UINT64 Operation, UINT64 Selector, BOOLEAN Recover, UINT64 *Value)
{
  volatile S7P_STAGE4_RECORD *R = Stage4Record ();
  S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
  EFI_STATUS Status;
  UINTN Outcome;
  UINT64 ExpectedAddress = 0;
  STATIC_ASSERT (sizeof (*G) == sizeof (R->LastGuardResult), "Guard ABI size");
  if (Value == NULL || Selector != 0 || !(Operation == S7pGuardBrk || Operation == S7pGuardUnmapped32 ||
      (Operation >= S7pGuardCurrentEl && Operation <= S7pGuardCntfrq) ||
      (Operation >= S7pGuardMidr && Operation <= S7pGuardTtbr0))) { return EFI_INVALID_PARAMETER; }
  *Value = 0;
  R->LastOperation = Operation; R->LastSelector = Selector; R->ProbeCount++;
  Stage4Publish (R->Stage, EFI_NOT_READY);
  if (Operation == S7pGuardUnmapped32) { ExpectedAddress = S7P_GUARD_UNMAPPED_ADDRESS; }
  if (ExpectedAddress != 0) {
    Status = Stage4PairLine (mGop, 19, "READ", (UINT32)ExpectedAddress, "OP", (UINT32)Operation);
  } else {
    Status = Stage4PairLine (mGop, 19, "PROBE", (UINT32)Operation, "INDEX", (UINT32)Selector);
  }
  if (EFI_ERROR (Status)) { return Status; }
  // No firmware/graphics calls occur inside the guard's temporary-vector window.
  Outcome = S7pGuardProbe (Operation, Selector, G);
  if (G->Version != S7P_GUARD_VERSION || G->Size != sizeof (*G) ||
      G->Operation != Operation || G->Selector != Selector || G->Outcome != Outcome ||
      (G->CurrentEl != 1 && G->CurrentEl != 2) ||
      G->OriginalVbar == 0 || (G->OriginalVbar & 0x7FF) != 0 ||
      G->OriginalVbar != G->RestoredVbar || G->OriginalDaif != G->RestoredDaif ||
      G->Address != ExpectedAddress) {
    return EFI_COMPROMISED_DATA;
  }
  if (R->CurrentEl != 0 && (G->CurrentEl != R->CurrentEl ||
      G->OriginalVbar != R->Vbar || G->OriginalDaif != R->Daif)) {
    return EFI_COMPROMISED_DATA;
  }
  if (Outcome == S7P_GUARD_RECOVERED) {
    R->RecoverCount++;
    CopyMem ((VOID *)(UINTN)&R->LastRecoveredResult[0], G, sizeof (*G));
    if (!Recover || G->FaultPc == 0 || G->Elr != G->FaultPc || G->RecoveryPc == 0) {
      return EFI_DEVICE_ERROR;
    }
    if (Operation == S7pGuardBrk) {
      if (G->Esr != (0xF2000000ULL | S7P_GUARD_BRK_IMMEDIATE)) { return EFI_COMPROMISED_DATA; }
      R->BrkRecovered = 1;
    } else if (Operation == S7pGuardUnmapped32) {
      if (G->Far != S7P_GUARD_UNMAPPED_ADDRESS || G->Address != S7P_GUARD_UNMAPPED_ADDRESS ||
          (G->Esr >> 26) != 0x25 || (G->Esr & 0x3F) < 4 || (G->Esr & 0x3F) > 7) {
        return EFI_COMPROMISED_DATA;
      }
      R->AbortRecovered = 1;
    } else { return EFI_INVALID_PARAMETER; }
  } else if (Outcome == S7P_GUARD_COMPLETED && !Recover) {
    R->ReadCount++; *Value = G->Value;
  } else { return Outcome == S7P_GUARD_REJECTED ? EFI_UNSUPPORTED : EFI_COMPROMISED_DATA; }
  R->ValidMask |= LShiftU64 (1, (UINTN)Operation);
  Stage4Publish (R->Stage, EFI_SUCCESS);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS ReadCpu (VOID)
{
  volatile S7P_STAGE4_RECORD *R = Stage4Record ();
  S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
  EFI_STATUS Status;
  UINT64 Value;
  struct { UINT64 Op; volatile UINT64 *Destination; } Fields[] = {
    { S7pGuardMidr, &R->Midr }, { S7pGuardMpidr, &R->Mpidr },
    { S7pGuardPfr0, &R->Pfr0 }, { S7pGuardMmfr0, &R->Mmfr0 },
    { S7pGuardCtr, &R->Ctr }, { S7pGuardCntfrq, &R->Cntfrq },
    { S7pGuardSctlr, &R->Sctlr }, { S7pGuardTcr, &R->Tcr }, { S7pGuardTtbr0, &R->Ttbr0 }
  };
  UINTN I;
  Stage4Publish (S4_SELFTEST, EFI_SUCCESS);
  Status = Probe (S7pGuardBrk, 0, TRUE, &Value);
  if (EFI_ERROR (Status)) { return Status; }
  R->CurrentEl = G->CurrentEl; R->Daif = G->OriginalDaif; R->Vbar = G->OriginalVbar;
  if (R->CurrentEl != 1 || R->Daif != 0x3C0) { return EFI_UNSUPPORTED; }
  Status = Probe (S7pGuardCurrentEl, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->CurrentEl) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardOriginalDaif, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->Daif) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardOriginalVbar, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->Vbar) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardUnmapped32, 0, TRUE, &Value);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage4PairLine (mGop, 16, "BRK", (UINT32)R->BrkRecovered, "ABORT", (UINT32)R->AbortRecovered);
  if (EFI_ERROR (Status)) { return Status; }
  Stage4Publish (S4_CPU, EFI_SUCCESS);
  for (I = 0; I < ARRAY_SIZE (Fields); I++) {
    Status = Probe (Fields[I].Op, 0, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; }
    *Fields[I].Destination = Value;
  }
  if ((R->Mpidr & 0x000000FF00FFFFFFULL) != 0) { return EFI_UNSUPPORTED; }
  Status = Stage4PairLine (mGop, 1, "EL", (UINT32)R->CurrentEl, "MIDR", (UINT32)R->Midr);
  if (!EFI_ERROR (Status)) { Status = Stage4HexLine (mGop, 2, "MPIDR", R->Mpidr, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage4HexLine (mGop, 3, "PFR0", R->Pfr0, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage4HexLine (mGop, 4, "MMFR0", R->Mmfr0, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage4HexLine (mGop, 5, "VBAR", R->Vbar, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage4PairLine (mGop, 6, "CNTFRQ", (UINT32)R->Cntfrq, "DAIF", (UINT32)R->Daif); }
  if (!EFI_ERROR (Status)) { Status = Stage4HexLine (mGop, 7, "FDT PTR", R->IncomingFdt, 16); }
  return Status;
}

STATIC EFI_STATUS ReadIcc (VOID)
{
  volatile S7P_STAGE4_RECORD *R = Stage4Record ();
  S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
  CONST CHAR8 *Pending[] = { "ICC SRE READ PENDING", "ICC CTLR READ PENDING", "ICC PMR READ PENDING",
    "ICC BPR1 READ PENDING", "ICC IGRPEN1 READ PENDING" };
  CONST CHAR8 *Done[] = { "ICC SRE DONE", "ICC CTLR DONE", "ICC PMR DONE", "ICC BPR1 DONE", "ICC IGRPEN1 DONE" };
  EFI_STATUS Status;
  UINTN I, Outcome;
  if (((R->Pfr0 >> 24) & 15) == 0) {
    R->IccStatus = EFI_UNSUPPORTED;
    Stage4DrawText (mGop, 1136, "CPU GIC INTERFACE ABSENT", 255,220,80);
    return EFI_UNSUPPORTED;
  }
  for (I = 0; I < 5; I++) {
    Status = Stage4IccBegin (R, I);
    if (EFI_ERROR (Status)) { return Status; }
    Stage4Publish (S4_ICC + I, EFI_NOT_READY);
    Status = Stage4DrawText (mGop, 96 + (8 + I) * 80, Pending[I], 255,220,80);
    if (EFI_ERROR (Status)) { return Status; }
    // PRE is visible before entering the temporary-vector window. No callbacks
    // or graphics are called from the guard, and no higher-EL return is promised.
    Outcome = S7pGuardProbe (S7pGuardIccSre + I, 0, G);
    Status = Stage4IccAccept (R, I, Outcome, G);
    Stage4Publish (S4_ICC + I, Status);
    if ((R->IccValidMask & ((UINT64)1 << I)) != 0) {
      EFI_STATUS DisplayStatus = Stage4HexLine (mGop, 8 + I, Done[I], G->Value, 16);
      if (!EFI_ERROR (Status) && EFI_ERROR (DisplayStatus)) { Status = DisplayStatus; }
    }
    if (EFI_ERROR (Status)) {
      if (Status == EFI_UNSUPPORTED) {
        Stage4DrawText (mGop, 1136, (R->IccValidMask & 1) != 0 && (R->IccSre & 1) == 0 ?
          "ICC SRE OFF - NO WRITE" : "ICC LOCAL UNDEFINED - STOP", 255,220,80);
      }
      return Status;
    }
  }
  return R->IccValidMask == 31 && R->IccAttemptedMask == 31 &&
         R->IccPendingOperation == 0 ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}

EFI_STATUS EFIAPI Stage4RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE4_RECORD *R = Stage4Record ();
  EFI_HANDLE Controller;
  EFI_STATUS Status;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = {0,0,0,0};
  (VOID)SystemTable;
  STATIC_ASSERT (sizeof (*R) == 1008, "Root record schema changed");
  ZeroMem ((VOID *)(UINTN)R, sizeof (*R));
  R->Version = S7P_STAGE4_RECORD_VERSION; R->Size = sizeof (*R);
  R->RunnerHandle = (UINTN)ImageHandle; R->BspIndex = MAX_UINT64;
  R->IccStatus = EFI_NOT_READY;
  // Own SEC pointer slot only: never dereference the incoming firmware address.
  R->IncomingFdt = *(CONST volatile UINT64 *)(UINTN)0xCF010000;
  Stage4Publish (S4_ENTERED, EFI_SUCCESS);
  Status = PrepareGop (ImageHandle, &Controller);
  if (EFI_ERROR (Status)) { Stage4Stop (NULL, Status); }
  R->GopHandle = (UINTN)Controller;
  Status = mGop->Blt (mGop, &Black, EfiBltVideoFill, 0,0,0,0,S7P_STAGE4_WIDTH,S7P_STAGE4_HEIGHT,0);
  if (EFI_ERROR (Status)) { Stage4Stop (mGop, Status); }
  Stage4Publish (S4_GOP_READY, EFI_SUCCESS);
  Status = Stage4DrawText (mGop, 96, "STAGE4 EL1 ICC READ PREFLIGHT", 255,220,80);
  if (!EFI_ERROR (Status)) { Status = Stage4DrawText (mGop, 1456, "HIGHER EL TRAPS MAY NOT RETURN", 255,220,80); }
  if (EFI_ERROR (Status)) { Stage4Stop (mGop, Status); }
  Status = ReadCpu ();
  if (!EFI_ERROR (Status)) { Status = ReadIcc (); }
  if (EFI_ERROR (Status)) {
    S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
    // Formatting outside the guard; preserve underlying status even if rendering fails.
    Stage4HexLine (mGop, 18, "LAST ESR", G->Esr, 16);
    Stage4Stop (mGop, Status);
  }
  Status = Stage4DrawText (mGop, 1536, "NO ICC WRITES - NO IRQ ENABLE", 64,255,96);
  if (!EFI_ERROR (Status)) { Status = Stage4PairLine (mGop, 19, "ICC VALID", (UINT32)R->IccValidMask, "TRIED", (UINT32)R->IccAttemptedMask); }
  if (!EFI_ERROR (Status)) { Status = Stage4DrawText (mGop, 96, "ICC READ SET COMPLETE", 64,255,96); }
  if (EFI_ERROR (Status)) { Stage4Stop (mGop, Status); }
  Stage4Stop (mGop, EFI_SUCCESS);
  return EFI_ABORTED;
}
