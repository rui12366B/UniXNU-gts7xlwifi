/** @file
  Foreground UI/evidence checks around a separate one-shot backend; terminal driver.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage5Common.h"
#include "Stage5Policy.h"
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Protocol/Cpu.h>
#include <Protocol/Timer.h>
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
  volatile S7P_STAGE5_RECORD *R = Stage5Record ();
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
  Stage5Publish (S5_GOP_LOAD, EFI_SUCCESS);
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
  return Stage5ValidateGop (mGop);
}

STATIC EFI_STATUS ReadControls (VOID)
{
  volatile S7P_STAGE5_RECORD *R = Stage5Record ();
  EFI_STATUS Status;
  UINTN I;
  struct { UINT64 (EFIAPI *Read)(VOID); volatile UINT64 *Value; } Reads[] = {
    { Stage5ReadCurrentEl, &R->CurrentEl }, { Stage5ReadSctlr, &R->Sctlr },
    { Stage5ReadTcr, &R->Tcr }, { Stage5ReadTtbr0, &R->Ttbr0 }, { Stage5ReadMair, &R->Mair }
  };
  Status = Stage5DrawText (mGop, 96 + 3 * 80, "CONTROL READ PENDING", 255,220,80);
  if (EFI_ERROR (Status)) { return Status; }
  for (I = 0; I < ARRAY_SIZE (Reads); I++) {
    R->PendingRead = I + 1;
    Stage5Publish (S5_CONTROL_READ, EFI_NOT_READY);
    *Reads[I].Value = Reads[I].Read ();
    R->ControlValidMask |= 1ULL << I;
    if (I == 0 && R->CurrentEl != 1) { return EFI_UNSUPPORTED; }
  }
  R->PendingRead = 0;
  Stage5Publish (S5_CONTROL_READ, EFI_SUCCESS);
  return R->ControlValidMask == 0x1F && (R->Sctlr & 1) != 0 && R->Ttbr0 != 0 ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}

STATIC EFI_STATUS ShowBefore (CONST S7P_IRQ_EVIDENCE *E)
{
  EFI_STATUS S;
  S = Stage5PairLine (mGop, 1, "EL", (UINT32)E->Before.Value[S7pIrqSnapEl], "FREQ", (UINT32)E->Frequency);
  if (!EFI_ERROR (S)) { S = Stage5HexLine (mGop, 2, "BSP GICR", E->Before.Value[S7pIrqSnapBsp], 16); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 3, "IGRP", (UINT32)E->Before.Value[S7pIrqSnapIgrpen], "GICD", (UINT32)E->Before.Value[S7pIrqSnapGicdCtlr]); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 4, "RD COUNT", E->ScanBefore.FrameCount, "GICD WORDS", E->ScanBefore.SpiWords); }
  if (!EFI_ERROR (S)) { S = Stage5DrawText (mGop, 96+5*80, "DELAY 10MS - DEADLINE 100MS", 80,220,255); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 6, "CTL", (UINT32)E->Before.Value[S7pIrqSnapTimerCtl], "PRIO", (UINT32)E->Before.Value[S7pIrqSnapPriority]); }
  if (!EFI_ERROR (S)) { S = Stage5HexLine (mGop, 7, "ORIGINAL CVAL", E->Before.Value[S7pIrqSnapCval], 16); }
  return S;
}

STATIC EFI_STATUS ShowRejected (CONST S7P_IRQ_EVIDENCE *E, UINTN Phase)
{
  CHAR8 Line[49];
  EFI_STATUS Status;
  UINTN Row;
  // This is recorded RAM evidence only. No register is read again, and a
  // rejection is never promoted to successful admission or IRQ completion.
  if (!Stage5EvidenceCanDisplay (E, (UINTN)E->Outcome) || E->Outcome != S7pIrqRejected) {
    return EFI_ACCESS_DENIED;
  }
  for (Row = 1; Row < 20; Row++) {
    Status = Stage5FormatRejectedLine (Line, sizeof (Line), E, Phase, Row);
    if (EFI_ERROR (Status)) { return Status; }
    Status = Stage5DrawText (mGop, 96 + Row * 80, Line, 255, 220, 80);
    if (EFI_ERROR (Status)) { return Status; }
  }
  // Publish the red rejection title after all evidence rows were rendered.
  Status = Stage5FormatRejectedLine (Line, sizeof (Line), E, Phase, 0);
  if (EFI_ERROR (Status)) { return Status; }
  return Stage5DrawText (mGop, 96, Line, 255, 64, 64);
}

STATIC EFI_STATUS ShowReturned (CONST S7P_IRQ_EVIDENCE *E, EFI_STATUS Result)
{
  EFI_STATUS S;
  // Call only after the independent display-safety predicate; no hidden fallbacks.
  if (!Stage5EvidenceCanDisplay (E, (UINTN)E->Outcome)) { return EFI_ACCESS_DENIED; }
  S = Stage5DrawText (mGop, 96+8*80, "BACKEND RETURNED", 80,220,255);
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 9, "IRQ", (UINT32)E->IrqEntries, "OWNED", (UINT32)E->OwnedCount); }
  if (!EFI_ERROR (S)) { S = Stage5HexLine (mGop, 10, "IAR INTID", E->IarRaw, 16); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 11, "EOI", (UINT32)E->EoiWrites, "DIR", (UINT32)E->DirWrites); }
  if (!EFI_ERROR (S)) { S = Stage5HexLine (mGop, 12, "IRQ COUNTER", E->IrqTick, 16); }
  if (!EFI_ERROR (S) && E->After.Value[S7pIrqSnapValid] == ((1ULL<<S7pIrqSnapValid)-1)) {
    S = Stage5PairLine (mGop, 13, "FINAL CTL", (UINT32)E->After.Value[S7pIrqSnapTimerCtl], "PPI EN", (UINT32)E->After.Value[S7pIrqSnapEnable]);
    if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop, 14, "GROUP", (UINT32)E->After.Value[S7pIrqSnapIgrpen], "GICD", (UINT32)E->After.Value[S7pIrqSnapGicdCtlr]); }
  } else if (!EFI_ERROR (S)) { S = Stage5DrawText (mGop,96+13*80,"FINAL SNAPSHOT INCOMPLETE",255,64,64); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop,15,"DAIF",(UINT32)E->FinalDaif,"VECTOR",(UINT32)E->VectorState); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop,16,"DIRTY",(UINT32)E->DirtyMask,"RESTORED",(UINT32)E->RestoreVerifiedMask); }
  if (!EFI_ERROR (S)) { S = Stage5PairLine (mGop,17,"FAILURE",(UINT32)E->FirstFailure,"CLEANUP",(UINT32)E->CleanupStatus); }
  if (!EFI_ERROR (S)) { S = Stage5HexLine (mGop,18,"PENDING ACTION",E->PendingAction,16); }
  if (!EFI_ERROR (S)) { S = Stage5DrawText (mGop,96+19*80,"DIAGNOSTIC ONLY - WINDOWS NOT YET",80,220,255); }
  if (!EFI_ERROR (S)) {
    CONST CHAR8 *Title = !EFI_ERROR (Result) ? "STAGE5 IRQ AND CLEANUP PASS" :
      E->Outcome == S7pIrqCleanupFailed ? "STAGE5 CLEANUP INCOMPLETE" :
      E->Outcome == S7pIrqRejected ? "STAGE5 PRECONDITION REJECTED" : "STAGE5 IRQ TEST FAILED";
    S = Stage5DrawText (mGop,96,Title,EFI_ERROR(Result)?255:64,EFI_ERROR(Result)?64:255,EFI_ERROR(Result)?64:96);
  }
  return S;
}

EFI_STATUS EFIAPI Stage5RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE5_RECORD *R = Stage5Record ();
  S7P_IRQ_EVIDENCE *E = (S7P_IRQ_EVIDENCE *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
  EFI_HANDLE Controller;
  EFI_STATUS Status, DrawStatus;
  VOID *Unexpected;
  UINTN Outcome;
  UINT64 Checks, Failed;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = {0,0,0,0};
  (VOID)SystemTable;
  ZeroMem ((VOID *)(UINTN)R, sizeof (*R));
  R->Version=S7P_STAGE5_RECORD_VERSION; R->Size=sizeof(*R); R->RunnerHandle=(UINTN)ImageHandle;
  R->EvidenceAddress=S7P_IRQ_EVIDENCE_ADDRESS; R->EvidenceSize=sizeof(*E);
  R->PrepareReturn=R->RunReturn=MAX_UINT64;
  R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000; // Never dereference the saved pointer.
  Stage5Publish (S5_ENTERED,EFI_SUCCESS);
  Status=PrepareGop(ImageHandle,&Controller);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  R->GopHandle=(UINTN)Controller;
  Status=mGop->Blt(mGop,&Black,EfiBltVideoFill,0,0,0,0,S7P_STAGE5_WIDTH,S7P_STAGE5_HEIGHT,0);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_GOP_READY,EFI_SUCCESS);
  Status=Stage5DrawText(mGop,96,"STAGE5 ONE SHOT IRQ PREFLIGHT",255,220,80);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  // Runtime sanity check complements the independent FV module whitelist.
  Status=gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Unexpected);
  if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Unexpected);
  if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=ReadControls();
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=Stage5DrawText(mGop,96+8*80,"READ/PREPARE PENDING",255,220,80);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_PREPARE,EFI_NOT_READY);
  // No GOP/BS callback is passed. Backend owns its evidence page and all hardware state.
  Outcome=S7pOneShotPrepare(E); R->PrepareReturn=Outcome;
  Stage5Summarize(R,E,Outcome);
  if(!Stage5EvidenceCanDisplay(E,Outcome)){Stage5Stop(EFI_DEVICE_ERROR);}
  WriteBackDataCacheRange(E,sizeof(*E));
  Status=Stage5ValidateReady(E,Outcome,&Checks,&Failed);R->PassedChecks=Checks;R->FailedCheck=Failed;
  if(EFI_ERROR(Status)){
    if(Outcome==S7pIrqRejected){Status=EFI_UNSUPPORTED;}
    DrawStatus=Outcome==S7pIrqRejected ? ShowRejected(E,1) : ShowReturned(E,Status);R->DisplayStatus=DrawStatus;
    Stage5Stop(Status);
  }
  Stage5Publish(S5_ADMITTED,EFI_SUCCESS);
  Status=ShowBefore(E);
  if(!EFI_ERROR(Status)){Status=Stage5DrawText(mGop,96+8*80,"ARMING ONE IRQ - WAIT",255,220,80);}
  if(EFI_ERROR(Status)){Stage5Stop(Status);} // Prepare has returned without hardware mutations.
  Stage5Publish(S5_ARMING,EFI_NOT_READY); // Persisted after final graphics work, before the first mutation.
  Outcome=S7pOneShotRun(E); R->RunReturn=Outcome;
  Stage5Summarize(R,E,Outcome);
  Stage5Publish(S5_RETURNED,EFI_NOT_READY);
  if(!Stage5EvidenceCanDisplay(E,Outcome)){Stage5Stop(EFI_DEVICE_ERROR);}
  WriteBackDataCacheRange(E,sizeof(*E));
  Status=Stage5ValidatePassed(E,Outcome,&Checks,&Failed);R->PassedChecks=Checks;R->FailedCheck=Failed;
  if(EFI_ERROR(Status) && E->FirstFailure==S7pIrqTimeout){Status=EFI_TIMEOUT;}
  Stage5Publish(S5_VALIDATED,Status);
  DrawStatus=Outcome==S7pIrqRejected ? ShowRejected(E,2) : ShowReturned(E,Status);R->DisplayStatus=DrawStatus;
  if(!EFI_ERROR(Status) && EFI_ERROR(DrawStatus)){Status=DrawStatus;}
  Stage5Stop(Status);
  return EFI_ABORTED;
}
