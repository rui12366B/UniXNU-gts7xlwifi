/** @file
  Bounded hardware-read preflight; never enables IRQs or returns to absent BDS.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage3Common.h"
#include "Stage3Policy.h"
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
  volatile S7P_STAGE3_RECORD *R = Stage3Record ();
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
  Stage3Publish (S3_GOP_LOAD, EFI_SUCCESS);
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
  return Stage3ValidateGop (mGop);
}

STATIC EFI_STATUS Probe (UINT64 Operation, UINT64 Selector, BOOLEAN Recover, UINT64 *Value)
{
  volatile S7P_STAGE3_RECORD *R = Stage3Record ();
  S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
  EFI_STATUS Status;
  UINTN Outcome;
  UINT64 ExpectedAddress = 0, FrameOffset;
  STATIC_ASSERT (sizeof (*G) == sizeof (R->LastGuardResult), "Guard ABI size");
  if (Value == NULL || Operation >= 64 || Selector > 7) { return EFI_INVALID_PARAMETER; }
  *Value = 0;
  R->LastOperation = Operation; R->LastSelector = Selector; R->ProbeCount++;
  Stage3Publish (R->Stage, EFI_NOT_READY);
  if (Operation == S7pGuardUnmapped32) { ExpectedAddress = S7P_GUARD_UNMAPPED_ADDRESS; }
  else if (Operation >= S7pGuardGicdPidr2 && Operation <= S7pGuardGicdCtlr) {
    CONST UINT64 Offsets[] = { 0xFFE8, 8, 4, 0 };
    ExpectedAddress = S7P_STAGE3_GICD_BASE + Offsets[Operation - S7pGuardGicdPidr2];
  } else if (Operation >= S7pGuardGicrTyper && Operation <= S7pGuardGicrIcfgr1) {
    CONST UINT64 Offsets[] = { 8, 4, 0x14, 0x10080, 0x10100, 0x10D00, 0x10C04 };
    if (!S7pGuardGetFrameOffset ((UINTN)Selector, &FrameOffset) ||
        FrameOffset > S7P_STAGE3_GICR_BYTES - 0x20000) { return EFI_INVALID_PARAMETER; }
    ExpectedAddress = S7P_STAGE3_GICR_BASE + FrameOffset + Offsets[Operation - S7pGuardGicrTyper];
  }
  if (ExpectedAddress != 0) {
    Status = Stage3PairLine (mGop, 19, "READ", (UINT32)ExpectedAddress, "OP", (UINT32)Operation);
  } else {
    Status = Stage3PairLine (mGop, 19, "PROBE", (UINT32)Operation, "INDEX", (UINT32)Selector);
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
  Stage3Publish (R->Stage, EFI_SUCCESS);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS ReadCpu (VOID)
{
  volatile S7P_STAGE3_RECORD *R = Stage3Record ();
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
  Stage3Publish (S3_SELFTEST, EFI_SUCCESS);
  Status = Probe (S7pGuardBrk, 0, TRUE, &Value);
  if (EFI_ERROR (Status)) { return Status; }
  R->CurrentEl = G->CurrentEl; R->Daif = G->OriginalDaif; R->Vbar = G->OriginalVbar;
  Status = Probe (S7pGuardCurrentEl, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->CurrentEl) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardOriginalDaif, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->Daif) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardOriginalVbar, 0, FALSE, &Value);
  if (EFI_ERROR (Status) || Value != R->Vbar) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardUnmapped32, 0, TRUE, &Value);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage3PairLine (mGop, 16, "BRK", (UINT32)R->BrkRecovered, "ABORT", (UINT32)R->AbortRecovered);
  if (EFI_ERROR (Status)) { return Status; }
  Stage3Publish (S3_CPU, EFI_SUCCESS);
  for (I = 0; I < ARRAY_SIZE (Fields); I++) {
    Status = Probe (Fields[I].Op, 0, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; }
    *Fields[I].Destination = Value;
  }
  if ((R->Mpidr & 0x000000FF00FFFFFFULL) != 0) { return EFI_UNSUPPORTED; }
  if (R->CurrentEl == 2) {
    Status = Probe (S7pGuardHcr, 0, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; } R->Hcr = Value;
    Status = Probe (S7pGuardCnthctl, 0, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; } R->Cnthctl = Value;
    Status = Probe (S7pGuardCntvoff, 0, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; } R->Cntvoff = Value;
  }
  Status = Stage3PairLine (mGop, 1, "EL", (UINT32)R->CurrentEl, "MIDR", (UINT32)R->Midr);
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 2, "MPIDR", R->Mpidr, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 3, "PFR0", R->Pfr0, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 4, "MMFR0", R->Mmfr0, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 5, "VBAR", R->Vbar, 16); }
  if (!EFI_ERROR (Status)) { Status = Stage3PairLine (mGop, 6, "CNTFRQ", (UINT32)R->Cntfrq, "DAIF", (UINT32)R->Daif); }
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 7, "FDT PTR", R->IncomingFdt, 16); }
  return Status;
}

STATIC EFI_STATUS ReadGic (VOID)
{
  volatile S7P_STAGE3_RECORD *R = Stage3Record ();
  S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
  S7P_STAGE3_SCAN Scan;
  EFI_STATUS Status;
  UINT64 Value, Base, Offset, Index;
  struct { UINT64 Op, Offset; volatile UINT64 *Destination; } Bsp[] = {
    { S7pGuardGicrWaker, 0x14, &R->BspWaker },
    { S7pGuardGicrIgroup0, 0x10080, &R->BspIgroup },
    { S7pGuardGicrIsenable0, 0x10100, &R->BspEnable },
    { S7pGuardGicrIgrpmod0, 0x10D00, &R->BspGroupmod },
    { S7pGuardGicrIcfgr1, 0x10C04, &R->BspIcfgr }
  };
  UINTN I;
  Stage3Publish (S3_GICD, EFI_SUCCESS);
  Status = Probe (S7pGuardGicdPidr2, 0, FALSE, &Value);
  if (EFI_ERROR (Status)) { return Status; } R->GicDPidr2 = Value;
  if (G->Address != S7P_STAGE3_GICD_BASE + 0xFFE8 ||
      (((Value >> 4) & 15) != 3 && ((Value >> 4) & 15) != 4)) { return EFI_UNSUPPORTED; }
  Status = Probe (S7pGuardGicdIidr, 0, FALSE, &Value);
  if (EFI_ERROR (Status)) { return Status; } R->GicDIidr = Value;
  if (G->Address != S7P_STAGE3_GICD_BASE + 8) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardGicdTyper, 0, FALSE, &Value);
  if (EFI_ERROR (Status)) { return Status; } R->GicDTyper = Value;
  if (G->Address != S7P_STAGE3_GICD_BASE + 4) { return EFI_COMPROMISED_DATA; }
  Status = Probe (S7pGuardGicdCtlr, 0, FALSE, &Value);
  if (EFI_ERROR (Status)) { return Status; } R->GicDCtlr = Value;
  if (G->Address != S7P_STAGE3_GICD_BASE) { return EFI_COMPROMISED_DATA; }
  Status = Stage3PairLine (mGop, 8, "GICD ID", (UINT32)R->GicDPidr2, "IIDR", (UINT32)R->GicDIidr);
  if (!EFI_ERROR (Status)) { Status = Stage3PairLine (mGop, 9, "GICD CTLR", (UINT32)R->GicDCtlr, "TYPE", (UINT32)R->GicDTyper); }
  if (EFI_ERROR (Status)) { return Status; }
  ZeroMem (&Scan, sizeof (Scan)); Scan.NextBase = S7P_STAGE3_GICR_BASE;
  Scan.BspAffinity = Stage3AffinityFromMpidr (R->Mpidr); Scan.BspIndex = MAX_UINT64;
  Stage3Publish (S3_GICR, EFI_SUCCESS);
  for (Index = 0; Index < 8 && !Scan.Complete; Index++) {
    if (!S7pGuardGetFrameOffset ((UINTN)Index, &Offset) ||
        Offset > S7P_STAGE3_GICR_BYTES - 0x20000) { return EFI_COMPROMISED_DATA; }
    Base = S7P_STAGE3_GICR_BASE + Offset;
    if (Base != Scan.NextBase) { return EFI_COMPROMISED_DATA; }
    R->Redist[Index].Base = Base;
    Status = Probe (S7pGuardGicrTyper, Index, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; }
    if (G->Address != Base + 8) { return EFI_COMPROMISED_DATA; }
    R->Redist[Index].Typer = Value; R->Redist[Index].Valid = 1;
    Status = Stage3AcceptRedist (&Scan, Base, Value);
    R->RdCount = Scan.Count; R->RdLast = Scan.Complete; R->BspIndex = Scan.BspIndex;
    if (EFI_ERROR (Status)) { return Status; }
    Status = Probe (S7pGuardGicrIidr, Index, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; }
    if (G->Address != Base + 4) { return EFI_COMPROMISED_DATA; }
    R->Redist[Index].Iidr = Value; R->Redist[Index].Valid |= 2;
    Status = Stage3PairLine (mGop, 10, "GICR COUNT", (UINT32)R->RdCount, "LAST", (UINT32)R->RdLast);
    if (EFI_ERROR (Status)) { return Status; }
  }
  if (!Scan.Complete || Scan.BspIndex >= Scan.Count) { return EFI_NOT_FOUND; }
  Base = R->Redist[Scan.BspIndex].Base;
  Status = Stage3HexLine (mGop, 11, "GICR BSP", Base, 16);
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 12, "GICR TYPE", R->Redist[Scan.BspIndex].Typer, 16); }
  if (EFI_ERROR (Status)) { return Status; }
  Stage3Publish (S3_BSP, EFI_SUCCESS);
  for (I = 0; I < ARRAY_SIZE (Bsp); I++) {
    Status = Probe (Bsp[I].Op, Scan.BspIndex, FALSE, &Value);
    if (EFI_ERROR (Status)) { return Status; }
    if (G->Address != Base + Bsp[I].Offset) { return EFI_COMPROMISED_DATA; }
    *Bsp[I].Destination = Value;
  }
  Status = Stage3PairLine (mGop, 13, "WAKER", (UINT32)R->BspWaker, "GROUP", (UINT32)R->BspIgroup);
  if (!EFI_ERROR (Status)) { Status = Stage3PairLine (mGop, 14, "ENABLE", (UINT32)R->BspEnable, "MODE", (UINT32)R->BspGroupmod); }
  if (!EFI_ERROR (Status)) { Status = Stage3HexLine (mGop, 15, "ICFGR1", R->BspIcfgr, 8); }
  return Status;
}

EFI_STATUS EFIAPI Stage3RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE3_RECORD *R = Stage3Record ();
  EFI_HANDLE Controller;
  EFI_STATUS Status;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = {0,0,0,0};
  (VOID)SystemTable;
  STATIC_ASSERT (sizeof (*R) == 944, "Root record schema changed");
  ZeroMem ((VOID *)(UINTN)R, sizeof (*R));
  R->Version = S7P_STAGE3_RECORD_VERSION; R->Size = sizeof (*R);
  R->RunnerHandle = (UINTN)ImageHandle; R->BspIndex = MAX_UINT64;
  R->IccStatus = EFI_UNSUPPORTED;
  // Own SEC pointer slot only: never dereference the incoming firmware address.
  R->IncomingFdt = *(CONST volatile UINT64 *)(UINTN)0xCF010000;
  Stage3Publish (S3_ENTERED, EFI_SUCCESS);
  Status = PrepareGop (ImageHandle, &Controller);
  if (EFI_ERROR (Status)) { Stage3Stop (NULL, Status); }
  R->GopHandle = (UINTN)Controller;
  Status = mGop->Blt (mGop, &Black, EfiBltVideoFill, 0,0,0,0,S7P_STAGE3_WIDTH,S7P_STAGE3_HEIGHT,0);
  if (EFI_ERROR (Status)) { Stage3Stop (mGop, Status); }
  Stage3Publish (S3_GOP_READY, EFI_SUCCESS);
  Status = Stage3DrawText (mGop, 96, "STAGE3 HARDWARE READ PREFLIGHT", 255,220,80);
  if (!EFI_ERROR (Status)) { Status = Stage3DrawText (mGop, 1456, "ICC SRE SKIP HIGHER EL UNKNOWN", 255,220,80); }
  if (EFI_ERROR (Status)) { Stage3Stop (mGop, Status); }
  Status = ReadCpu ();
  if (!EFI_ERROR (Status)) { Status = ReadGic (); }
  if (EFI_ERROR (Status)) {
    S7P_GUARD_RESULT *G = (S7P_GUARD_RESULT *)(UINTN)&R->LastGuardResult[0];
    // Formatting outside the guard; preserve underlying status even if rendering fails.
    Stage3HexLine (mGop, 18, "LAST ESR", G->Esr, 16);
    Stage3Stop (mGop, Status);
  }
  Status = Stage3DrawText (mGop, 1536, "NO GIC OR TIMER WRITES", 64,255,96);
  if (!EFI_ERROR (Status)) { Status = Stage3PairLine (mGop, 19, "READS", (UINT32)R->ReadCount, "RECOVERED", (UINT32)R->RecoverCount); }
  if (!EFI_ERROR (Status)) { Status = Stage3DrawText (mGop, 96, "STAGE3 READ SET COMPLETE", 64,255,96); }
  if (EFI_ERROR (Status)) { Stage3Stop (mGop, Status); }
  Stage3Stop (mGop, EFI_SUCCESS);
  return EFI_ABORTED;
}
