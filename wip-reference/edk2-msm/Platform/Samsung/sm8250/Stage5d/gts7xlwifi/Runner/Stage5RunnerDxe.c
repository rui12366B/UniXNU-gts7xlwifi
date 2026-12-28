/** @file
  Foreground UI/evidence checks around a separate one-shot backend; terminal driver.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage5Common.h"
#include "Stage5Policy.h"
#include "S7pInheritedIrq.h"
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


STATIC BOOLEAN DisplaySafe (CONST S7P_IRQ_EVIDENCE *E, CONST S7P_INHERITED_IRQ *H, UINTN Outcome)
{
  return Stage5EvidenceCanDisplay (E, Outcome) && H->Magic == S7P_INHERITED_MAGIC &&
    H->Version == S7P_INHERITED_VERSION && H->Size == sizeof (*H) && H->Outcome == Outcome &&
    H->FinalDaif == E->FinalDaif && H->FinalVbar == E->FinalVbar;
}

STATIC EFI_STATUS ShowInherited (CONST S7P_IRQ_EVIDENCE *E, CONST S7P_INHERITED_IRQ *H, UINTN Outcome, EFI_STATUS Result)
{
  EFI_STATUS S;
  CONST CHAR8 *Title;
  if (!DisplaySafe (E, H, Outcome)) { return EFI_ACCESS_DENIED; }
  Title = Outcome == 64 ? (EFI_ERROR (Result) ? "IRQ EVIDENCE POLICY FAILED" : "REAL IRQ AND INITIAL TIMER RESTORED") :
    Outcome == 65 ? "IRQ FAILED - SEE RESTORE STATUS" :
    Outcome == 66 ? "INHERITED IRQ PRECONDITION REJECTED" :
    Outcome == 68 ? "TIMER PENDING DID NOT CLEAR" : "IRQ RESTORE INCOMPLETE - HOLD";
  S=Stage5PairLine(mGop,1,"OUTCOME",(UINT32)Outcome,"FAIL",(UINT32)H->FirstFailure);
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,2,"IRQ",(UINT32)E->IrqEntries,"OWNED",(UINT32)E->OwnedCount);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,3,"IAR",(UINT32)E->IarReads,"EOI",(UINT32)E->EoiWrites);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,4,"DIR",(UINT32)E->DirWrites,"RESTORE",(UINT32)H->RestoreVerified);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,5,"START CTL",(UINT32)H->InitialCtl,"STOP CTL",(UINT32)H->StoppedCtl);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,6,"FINAL CTL",(UINT32)H->FinalCtl,"INNER",(UINT32)H->InnerOutcome);}
  if(!EFI_ERROR(S)){S=Stage5HexLine(mGop,7,"PENDING BEFORE",H->InitialPending,16);}
  if(!EFI_ERROR(S)){S=Stage5HexLine(mGop,8,"PENDING STOP",H->StoppedPending,16);}
  if(!EFI_ERROR(S)){S=Stage5HexLine(mGop,9,"PENDING FINAL",H->FinalPending,16);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,10,"CLEAR",(UINT32)H->ClearSeen,"REASSERT",(UINT32)H->ReassertSeen);}
  if(!EFI_ERROR(S)){S=Stage5HexLine(mGop,11,"CVAL BEFORE",H->InitialCval,16);}
  if(!EFI_ERROR(S)){S=Stage5HexLine(mGop,12,"CVAL FINAL",H->FinalCval,16);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,13,"INNER DIRTY",(UINT32)E->DirtyMask,"OUTER",(UINT32)H->OuterDirty);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,14,"CLEANUP",(UINT32)H->InnerCleanup,"GATES",(UINT32)H->GateCheckFlags);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,15,"DAIF",(UINT32)E->FinalDaif,"VECTOR",(UINT32)E->VectorState);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,16,"INNER FAIL",(UINT32)H->InnerFirstFailure,"OUTER FAIL",(UINT32)H->OuterFirstFailure);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,17,"STAGE",(UINT32)H->Stage,"ACTIONS",(UINT32)E->ActionCount);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,18,"CHECK FAIL",(UINT32)Stage5Record()->FailedCheck,"STOPPED",(UINT32)H->TerminalStoppedVerified);}
  if(!EFI_ERROR(S)){S=Stage5PairLine(mGop,19,"IVALID",(UINT32)H->InitialSnapshot.Value[S7pIrqSnapValid],"FVALID",(UINT32)H->FinalSnapshot.Value[S7pIrqSnapValid]);}
  // Missing complete snapshots are shown as unread, never as measured zero.
  if (!EFI_ERROR(S) && H->InitialSnapshot.Value[S7pIrqSnapValid] != 0x7FFFFFF) {
    S=Stage5DrawText(mGop,96+5*80,"START CTL UNREAD",255,220,80);
    if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96+7*80,"PENDING BEFORE UNREAD",255,220,80);}
    if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96+11*80,"CVAL BEFORE UNREAD",255,220,80);}
  }
  if (!EFI_ERROR(S) && !(H->Flags & S7P_IF_INNER_PREPARED)) {
    if(H->InitialSnapshot.Value[S7pIrqSnapValid] == 0x7FFFFFF){S=Stage5HexLine(mGop,5,"START CTL",H->InitialCtl,16);}
    if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96+8*80,"PENDING STOP UNCONFIRMED",255,220,80);}
  }
  if (!EFI_ERROR(S) && H->FinalSnapshot.Value[S7pIrqSnapValid] != 0x7FFFFFF) {
    S=Stage5DrawText(mGop,96+6*80,"FINAL CTL UNREAD",255,220,80);
    if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96+9*80,"PENDING FINAL UNREAD",255,220,80);}
    if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96+12*80,"CVAL FINAL UNREAD",255,220,80);}
  }
  if(!EFI_ERROR(S)){S=Stage5DrawText(mGop,96,Title,!EFI_ERROR(Result)?64:255,!EFI_ERROR(Result)?255:80,!EFI_ERROR(Result)?96:64);}
  return S;
}

EFI_STATUS EFIAPI Stage5RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE5_RECORD *R=Stage5Record();
  S7P_IRQ_EVIDENCE *E=(S7P_IRQ_EVIDENCE *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
  S7P_INHERITED_IRQ *H=(S7P_INHERITED_IRQ *)(UINTN)S7P_INHERITED_ADDRESS;
  EFI_HANDLE Controller; EFI_STATUS Status,DrawStatus; VOID *Unexpected; UINTN Outcome;
  UINT64 Passed=0,Failed=0;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black={0,0,0,0};
  (VOID)SystemTable;
  ZeroMem((VOID *)(UINTN)R,sizeof(*R));R->Version=1;R->Size=sizeof(*R);R->RunnerHandle=(UINTN)ImageHandle;
  R->EvidenceAddress=S7P_IRQ_EVIDENCE_ADDRESS;R->EvidenceSize=sizeof(*E);R->PrepareReturn=R->RunReturn=MAX_UINT64;
  R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
  Stage5Publish(S5_ENTERED,EFI_SUCCESS);
  Status=PrepareGop(ImageHandle,&Controller);if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=Stage5ValidateGop(mGop);if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=mGop->Blt(mGop,&Black,EfiBltVideoFill,0,0,0,0,S7P_STAGE5_WIDTH,S7P_STAGE5_HEIGHT,0);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_GOP_READY,EFI_SUCCESS);
  Status=Stage5DrawText(mGop,96,"INHERITED TIMER - ONE REAL IRQ TEST",255,220,80);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Unexpected);if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Unexpected);if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=ReadControls();if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_PREPARE,EFI_NOT_READY);
  Outcome=S7pInheritedIrq(E);R->PrepareReturn=Outcome;
  R->RunReturn=H->InnerEntered?H->InnerOutcome:MAX_UINT64;
  Stage5Summarize(R,E,Outcome);
  if(!DisplaySafe(E,H,Outcome)){Stage5Stop(EFI_DEVICE_ERROR);}
  R->DisplaySafe=1;WriteBackDataCacheRange(E,sizeof(*E));WriteBackDataCacheRange(H,sizeof(*H));
  Status=Outcome==64?Stage5ValidateInherited(E,H,Outcome,&Passed,&Failed):Outcome==66?EFI_UNSUPPORTED:EFI_DEVICE_ERROR;
  R->PassedChecks=Passed;R->FailedCheck=Failed;
  Stage5Publish(S5_VALIDATED,Status);
  DrawStatus=ShowInherited(E,H,Outcome,Status);R->DisplayStatus=DrawStatus;
  if(!EFI_ERROR(Status)&&EFI_ERROR(DrawStatus)){Status=DrawStatus;}
  Stage5Stop(Status);
  return EFI_ABORTED;
}
