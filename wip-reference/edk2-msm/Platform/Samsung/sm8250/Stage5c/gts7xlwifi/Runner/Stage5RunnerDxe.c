/** @file
  Foreground UI/evidence checks around a separate one-shot backend; terminal driver.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage5Common.h"
#include "Stage5Policy.h"
#include "S7pTimerHandoff.h"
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


STATIC BOOLEAN DisplaySafe (CONST S7P_IRQ_EVIDENCE *E, CONST S7P_TIMER_HANDOFF *H, UINTN Outcome)
{
  if (E->Magic != S7P_IRQ_MAGIC || E->Version != 1 || E->Size != sizeof (*E) ||
      H->Magic != S7P_HANDOFF_MAGIC || H->Version != 1 || H->Size != sizeof (*H) ||
      Outcome < 32 || Outcome > 36 || E->Outcome != Outcome || H->Outcome != Outcome ||
      E->ReturnSafe != 1 || E->FinalDaif != 0x3C0 || E->FinalVbar == 0 ||
      (E->FinalVbar & 0x7FF) != 0) { return FALSE; }
  return (E->VectorState == 0 && E->FinalVbar == E->OriginalVbar) ||
         (E->VectorState == 1 && E->FinalVbar == E->PrivateVbar);
}

STATIC BOOLEAN ValidRestoration (CONST S7P_IRQ_EVIDENCE *E, CONST S7P_TIMER_HANDOFF *H)
{
  UINTN I;
  CONST UINT64 *B = E->Before.Value, *A = E->After.Value, *S = H->StoppedSnapshot.Value;
  if (H->RestoreVerified != 1 || E->CleanupStatus != 1 || E->DirtyMask != 0 || E->RestoreVerifiedMask != 1 ||
      E->VectorState != 0 || E->Fatal != 0 || E->IrqEntries || E->IarReads || E->EoiWrites || E->DirWrites ||
      E->OwnedCount || E->UnexpectedCount || E->SpuriousCount || E->Armed || E->PendingAction ||
      E->BrkPassed != 1 || E->AbortPassed != 1 || E->FaultCount != 2 || E->ActionCount != 2 ||
      E->Actions[0].Action != S7pIrqActTimerMask || E->Actions[0].Intended != 2 || E->Actions[0].Result != 1 ||
      E->Actions[1].Action != S7pIrqActControlRestore || E->Actions[1].Intended != 1 || E->Actions[1].Result != 1 ||
      (E->Actions[0].Readback & 3) != 2 || (E->Actions[1].Readback & 3) != 1 ||
      H->Stage != 7 || (H->Flags & 0x3FF) != 0x3FF || (H->Flags & ~0xFFFULL) != 0 ||
      H->PollLimit != S7P_IRQ_POLL_LIMIT || H->StallLimit != S7P_IRQ_STAGNANT_LIMIT ||
      H->ClearReads == 0 || H->ClearReads > H->PollLimit || H->ReassertReads == 0 || H->ReassertReads > H->PollLimit ||
      H->ClearSeen > 1 || H->ReassertSeen > 1 ||
      (H->ClearSeen == 1 && (H->StopPending & S7P_IRQ_BIT) != 0) ||
      (H->ReassertSeen == 1 && (H->FinalPending & S7P_IRQ_BIT) == 0) ||
      B[S7pIrqSnapValid] != 0x7FFFFFF || A[S7pIrqSnapValid] != 0x7FFFFFF || S[S7pIrqSnapValid] != 0x7FFFFFF ||
      B[S7pIrqSnapVbar] != E->PrivateVbar || A[S7pIrqSnapVbar] != E->PrivateVbar || S[S7pIrqSnapVbar] != E->PrivateVbar ||
      B[S7pIrqSnapDaif] != 0x3C0 || A[S7pIrqSnapDaif] != 0x3C0 || S[S7pIrqSnapDaif] != 0x3C0 ||
      H->InitialCtl != 5 || (H->StopCtl & 3) != 2 || H->FinalCtl != 5 ||
      H->InitialCval != H->StopCval || H->InitialCval != H->FinalCval ||
      B[S7pIrqSnapCval] != H->InitialCval || S[S7pIrqSnapCval] != H->StopCval || A[S7pIrqSnapCval] != H->FinalCval ||
      B[S7pIrqSnapTimerCtl] != H->InitialCtl || S[S7pIrqSnapTimerCtl] != H->StopCtl || A[S7pIrqSnapTimerCtl] != H->FinalCtl ||
      !(H->InitialPending & S7P_IRQ_BIT) || H->InitialPending != B[S7pIrqSnapPending] ||
      H->FinalPending != A[S7pIrqSnapPending] ||
      E->ScanValidBefore != 1 || E->ScanValidAfter != 1 ||
      CompareMem (&E->ScanBefore, &E->ScanAfter, sizeof (E->ScanBefore)) != 0) { return FALSE; }
  for (I = 0; I < S7pIrqSnapValid; I++) {
    if (I == S7pIrqSnapCounter || I == S7pIrqSnapVbar || I == S7pIrqSnapTimerCtl || I == S7pIrqSnapPending) { continue; }
    if (B[I] != A[I] || B[I] != S[I]) { return FALSE; }
  }
  for (I = 2; I < S7P_IRQ_MAX_ACTIONS; I++) {
    if (E->Actions[I].Action || E->Actions[I].Intended || E->Actions[I].Readback || E->Actions[I].Result) { return FALSE; }
  }
  return H->Reserved[0] == 0 && H->Reserved[1] == 0;
}

STATIC EFI_STATUS ShowHandoff (CONST S7P_IRQ_EVIDENCE *E, CONST S7P_TIMER_HANDOFF *H, UINTN Outcome, EFI_STATUS Result)
{
  EFI_STATUS S;
  CONST CHAR8 *Title;
  if (!DisplaySafe (E, H, Outcome)) { return EFI_ACCESS_DENIED; }
  Title = ((Outcome == 32 && EFI_ERROR (Result)) || (Outcome == 33 && Result == EFI_COMPROMISED_DATA)) ? "TIMER EVIDENCE POLICY FAILED" :
    Outcome == 32 ? "TIMER CONFIG AND SIGNAL RESTORED" :
    Outcome == 33 ? "TIMER RESTORED - SIGNAL UNCONFIRMED" :
    Outcome == 34 ? "TIMER HANDOFF PRECONDITION REJECTED" :
    Outcome == 35 ? "TIMER OP FAILED - SEE RESTORE STATUS" : "TIMER CONFIG RESTORE INCOMPLETE";
  S = Stage5PairLine (mGop,1,"OUTCOME",(UINT32)Outcome,"FAIL",(UINT32)H->FirstFailure);
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,2,"START CTL",(UINT32)H->InitialCtl,"STOP CTL",(UINT32)H->StopCtl); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,3,"FINAL CTL",(UINT32)H->FinalCtl,"RESTORE",(UINT32)H->RestoreVerified); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,4,"PENDING BEFORE",H->InitialPending,16); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,5,"PENDING STOP",H->StopPending,16); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,6,"PENDING FINAL",H->FinalPending,16); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,7,"CLEAR",(UINT32)H->ClearSeen,"REASSERT",(UINT32)H->ReassertSeen); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,8,"CVAL BEFORE",H->InitialCval,16); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,9,"CVAL STOP",H->StopCval,16); }
  if (!EFI_ERROR(S)) { S=Stage5HexLine(mGop,10,"CVAL FINAL",H->FinalCval,16); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,11,"IRQ",(UINT32)E->IrqEntries,"IAR",(UINT32)E->IarReads); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,12,"EOI",(UINT32)E->EoiWrites,"DIR",(UINT32)E->DirWrites); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,13,"DIRTY",(UINT32)E->DirtyMask,"RESTORED",(UINT32)E->RestoreVerifiedMask); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,14,"DAIF",(UINT32)E->FinalDaif,"VECTOR",(UINT32)E->VectorState); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,15,"CLEAR READS",(UINT32)H->ClearReads,"REASSERT READS",(UINT32)H->ReassertReads); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,16,"BRK",(UINT32)E->BrkPassed,"ABORT",(UINT32)E->AbortPassed); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,17,"FAILURE",(UINT32)E->FirstFailure,"CLEANUP",(UINT32)E->CleanupStatus); }
  if (!EFI_ERROR(S)) { S=Stage5PairLine(mGop,18,"STAGE",(UINT32)H->Stage,"BVALID",(UINT32)E->Before.Value[S7pIrqSnapValid]); }
  if (!EFI_ERROR(S)) { S=Stage5DrawText(mGop,96+19*80,"DIAGNOSTIC TIMER HANDOFF ONLY",80,220,255); }
  if (!EFI_ERROR(S)) { S=Stage5DrawText(mGop,96,Title,!EFI_ERROR(Result)?64:255,!EFI_ERROR(Result)?255:80,!EFI_ERROR(Result)?96:64); }
  return S;
}

EFI_STATUS EFIAPI Stage5RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE5_RECORD *R=Stage5Record();
  S7P_IRQ_EVIDENCE *E=(S7P_IRQ_EVIDENCE *)(UINTN)S7P_IRQ_EVIDENCE_ADDRESS;
  S7P_TIMER_HANDOFF *H=(S7P_TIMER_HANDOFF *)(UINTN)S7P_HANDOFF_ADDRESS;
  EFI_HANDLE Controller; EFI_STATUS Status,DrawStatus; VOID *Unexpected; UINTN Outcome;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black={0,0,0,0};
  (VOID)SystemTable;
  ZeroMem((VOID *)(UINTN)R,sizeof(*R)); R->Version=1;R->Size=sizeof(*R);R->RunnerHandle=(UINTN)ImageHandle;
  R->EvidenceAddress=S7P_IRQ_EVIDENCE_ADDRESS;R->EvidenceSize=sizeof(*E);R->PrepareReturn=R->RunReturn=MAX_UINT64;
  R->IncomingFdt=*(CONST volatile UINT64 *)(UINTN)0xCF010000;
  Stage5Publish(S5_ENTERED,EFI_SUCCESS);
  Status=PrepareGop(ImageHandle,&Controller);if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=Stage5ValidateGop(mGop);if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=mGop->Blt(mGop,&Black,EfiBltVideoFill,0,0,0,0,S7P_STAGE5_WIDTH,S7P_STAGE5_HEIGHT,0);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_GOP_READY,EFI_SUCCESS);
  Status=Stage5DrawText(mGop,96,"TIMER HANDOFF - OBSERVE AND RESTORE",255,220,80);
  if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Status=gBS->LocateProtocol(&gEfiCpuArchProtocolGuid,NULL,&Unexpected);if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=gBS->LocateProtocol(&gEfiTimerArchProtocolGuid,NULL,&Unexpected);if(Status!=EFI_NOT_FOUND){Stage5Stop(EFI_COMPROMISED_DATA);}
  Status=ReadControls();if(EFI_ERROR(Status)){Stage5Stop(Status);}
  Stage5Publish(S5_PREPARE,EFI_NOT_READY);
  Outcome=S7pTimerHandoff(E);R->PrepareReturn=Outcome;
  Stage5Summarize(R,E,Outcome);
  if(!DisplaySafe(E,H,Outcome)){Stage5Stop(EFI_DEVICE_ERROR);}
  R->DisplaySafe=1;WriteBackDataCacheRange(E,sizeof(*E));WriteBackDataCacheRange(H,sizeof(*H));
  Status=Outcome==32?EFI_SUCCESS:Outcome==33?EFI_NOT_READY:Outcome==34?EFI_UNSUPPORTED:EFI_DEVICE_ERROR;
  if((Outcome==32 || Outcome==33) && !ValidRestoration(E,H)){Status=EFI_COMPROMISED_DATA;}
  if(Outcome==32 && (H->ClearSeen!=1 || H->ReassertSeen!=1 || H->FirstFailure!=0 || E->FirstFailure!=0 || (H->Flags&0xC00)!=0)){Status=EFI_COMPROMISED_DATA;}
  Stage5Publish(S5_VALIDATED,Status);
  // A backend success rejected by foreground policy must not keep a green title.
  DrawStatus=ShowHandoff(E,H,Outcome,Status);R->DisplayStatus=DrawStatus;
  if(!EFI_ERROR(Status)&&EFI_ERROR(DrawStatus)){Status=DrawStatus;}
  Stage5Stop(Status);
  return EFI_ABORTED;
}
