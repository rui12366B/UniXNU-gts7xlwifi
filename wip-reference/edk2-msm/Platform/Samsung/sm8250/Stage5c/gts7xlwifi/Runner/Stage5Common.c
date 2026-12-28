/** @file
  Shared bounded RAM record and large ASCII status rendering.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage5Common.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>


typedef struct { CHAR8 Ch; UINT8 Row[7]; } GLYPH;
STATIC CONST GLYPH mGlyphs[] = {
  {' ',{0,0,0,0,0,0,0}}, {'A',{14,17,17,31,17,17,17}},
  {'B',{30,17,17,30,17,17,30}}, {'C',{14,17,16,16,16,17,14}},
  {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
  {'F',{31,16,16,30,16,16,16}}, {'G',{14,17,16,23,17,17,15}},
  {'H',{17,17,17,31,17,17,17}}, {'I',{14,4,4,4,4,4,14}},
  {'J',{7,2,2,2,2,18,12}}, {'K',{17,18,20,24,20,18,17}},
  {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}},
  {'N',{17,25,25,21,19,19,17}}, {'O',{14,17,17,17,17,17,14}},
  {'P',{30,17,17,30,16,16,16}}, {'Q',{14,17,17,17,21,18,13}},
  {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}},
  {'T',{31,4,4,4,4,4,4}}, {'U',{17,17,17,17,17,17,14}},
  {'V',{17,17,17,17,17,10,4}}, {'W',{17,17,17,21,21,21,10}},
  {'X',{17,17,10,4,10,17,17}}, {'Y',{17,17,10,4,4,4,4}},
  {'Z',{31,1,2,4,8,16,31}}, {'0',{14,17,19,21,25,17,14}},
  {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}},
  {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}},
  {'5',{31,16,16,30,1,1,30}}, {'6',{14,16,16,30,17,17,14}},
  {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
  {'9',{14,17,17,15,1,1,14}}, {':',{0,4,4,0,4,4,0}},
  {'-',{0,0,0,31,0,0,0}}, {'/',{1,2,2,4,8,8,16}},
  {'.',{0,0,0,0,0,4,4}}
};

volatile S7P_STAGE5_RECORD *Stage5Record (VOID)
{
  return (volatile S7P_STAGE5_RECORD *)(UINTN)S7P_STAGE5_RECORD_ADDRESS;
}

VOID Stage5Publish (UINT64 Stage, EFI_STATUS Status)
{
  volatile S7P_STAGE5_RECORD *R = Stage5Record ();
  R->Magic = 0;
  R->Sequence = (R->Sequence & ~1ULL) + 1;
  WriteBackDataCacheRange ((VOID *)(UINTN)R, sizeof (*R));
  R->Stage = Stage; R->Status = Status;
  MemoryFence ();
  R->Magic = S7P_STAGE5_RECORD_MAGIC;
  R->Sequence++;
  WriteBackDataCacheRange ((VOID *)(UINTN)R, sizeof (*R));
}

EFI_STATUS Stage5ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
  if (Gop == NULL || Gop->QueryMode == NULL || Gop->SetMode == NULL ||
      Gop->Blt == NULL || Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Mode->MaxMode != 1 || Gop->Mode->Mode != 0 ||
      Gop->Mode->SizeOfInfo < sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) ||
      Gop->Mode->Info->Version != 0 ||
      Gop->Mode->Info->HorizontalResolution != S7P_STAGE5_WIDTH ||
      Gop->Mode->Info->VerticalResolution != S7P_STAGE5_HEIGHT ||
      Gop->Mode->Info->PixelsPerScanLine != S7P_STAGE5_WIDTH ||
      Gop->Mode->Info->PixelFormat != PixelBlueGreenRedReserved8BitPerColor ||
      Gop->Mode->FrameBufferBase != S7P_STAGE5_FRAME_BASE ||
      Gop->Mode->FrameBufferSize != S7P_STAGE5_FRAME_BYTES) {
    return EFI_COMPROMISED_DATA;
  }
  return EFI_SUCCESS;
}

STATIC CONST GLYPH *FindGlyph (CHAR8 Ch)
{
  UINTN I;
  for (I = 0; I < ARRAY_SIZE (mGlyphs); I++) {
    if (mGlyphs[I].Ch == Ch) { return &mGlyphs[I]; }
  }
  return NULL;
}

EFI_STATUS Stage5DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue)
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = { 0, 0, 0, 0 };
  EFI_STATUS Status;
  UINTN Length, I, Row, Col, Run;
  CONST GLYPH *Glyph;
  if (EFI_ERROR (Stage5ValidateGop (Gop)) || Text == NULL ||
      Y > S7P_STAGE5_HEIGHT - 64) { return EFI_INVALID_PARAMETER; }
  for (Length = 0; Length < 49 && Text[Length] != 0; Length++) {
    if (FindGlyph (Text[Length]) == NULL) { return EFI_UNSUPPORTED; }
  }
  if (Length == 49) { return EFI_BAD_BUFFER_SIZE; }
  Pixel.Blue = Blue; Pixel.Green = Green; Pixel.Red = Red; Pixel.Reserved = 0;
  Status = Gop->Blt (Gop, &Black, EfiBltVideoFill, 0, 0, 64, Y, 2352, 64, 0);
  if (EFI_ERROR (Status)) { return Status; }
  for (I = 0; I < Length; I++) {
    Glyph = FindGlyph (Text[I]);
    for (Row = 0; Row < 7; Row++) {
      for (Col = 0; Col < 5; Col += Run) {
        Run = 1;
        if ((Glyph->Row[Row] & (16U >> Col)) == 0) { continue; }
        while (Col + Run < 5 && (Glyph->Row[Row] & (16U >> (Col + Run))) != 0) {
          Run++;
        }
        Status = Gop->Blt (Gop, &Pixel, EfiBltVideoFill, 0, 0,
          64 + I * 48 + Col * 8, Y + Row * 8, Run * 8, 8, 0);
        if (EFI_ERROR (Status)) { return Status; }
      }
    }
  }
  return EFI_SUCCESS;
}

NORETURN VOID Stage5Stop (EFI_STATUS Status)
{
  volatile S7P_STAGE5_RECORD *R = Stage5Record ();
  if (EFI_ERROR (Status) && R->FailureStage == 0) { R->FailureStage = R->Stage; }
  // No implicit drawing: caller must explicitly establish ReturnSafe first.
  Stage5Publish (EFI_ERROR (Status) ? S5_FAILURE : S5_SUCCESS, Status);
  CpuDeadLoop ();
  UNREACHABLE ();
}

EFI_STATUS Stage5FormatHexLine (CHAR8 *Out, UINTN Capacity, CONST CHAR8 *Label,
  UINT64 Value, UINTN Digits)
{
  STATIC CONST CHAR8 Hex[] = "0123456789ABCDEF";
  UINTN Length = 0, I;
  if (Out == NULL || Label == NULL || (Digits != 8 && Digits != 16)) { return EFI_INVALID_PARAMETER; }
  while (Length < 48 && Label[Length] != 0) { Length++; }
  if (Length == 48 || Length + Digits + 1 > 48 || Capacity <= Length + Digits + 1) {
    return EFI_BAD_BUFFER_SIZE;
  }
  if (Digits == 8 && Value > MAX_UINT32) { return EFI_BAD_BUFFER_SIZE; }
  for (I = 0; I < Length; I++) { Out[I] = Label[I]; }
  Out[Length++] = ' ';
  for (I = 0; I < Digits; I++) { Out[Length + I] = Hex[(Value >> (4 * (Digits - 1 - I))) & 15]; }
  Out[Length + Digits] = 0;
  return EFI_SUCCESS;
}

EFI_STATUS Stage5HexLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row,
  CONST CHAR8 *Label, UINT64 Value, UINTN Digits)
{
  CHAR8 Line[49];
  EFI_STATUS Status;
  if (Row >= 20) { return EFI_INVALID_PARAMETER; }
  Status = Stage5FormatHexLine (Line, sizeof (Line), Label, Value, Digits);
  if (EFI_ERROR (Status)) { return Status; }
  return Stage5DrawText (Gop, 96 + Row * 80, Line, 80, 220, 255);
}

EFI_STATUS Stage5PairLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row,
  CONST CHAR8 *FirstLabel, UINT32 First, CONST CHAR8 *SecondLabel, UINT32 Second)
{
  CHAR8 FirstLine[49], SecondLine[49], Line[49];
  EFI_STATUS Status;
  UINTN A, B, I;
  if (Row >= 20) { return EFI_INVALID_PARAMETER; }
  Status = Stage5FormatHexLine (FirstLine, sizeof (FirstLine), FirstLabel, First, 8);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage5FormatHexLine (SecondLine, sizeof (SecondLine), SecondLabel, Second, 8);
  if (EFI_ERROR (Status)) { return Status; }
  for (A = 0; FirstLine[A] != 0; A++) { }
  for (B = 0; SecondLine[B] != 0; B++) { }
  if (A + B + 1 > 48) { return EFI_BAD_BUFFER_SIZE; }
  for (I = 0; I < A; I++) { Line[I] = FirstLine[I]; }
  Line[A++] = ' ';
  for (I = 0; I <= B; I++) { Line[A + I] = SecondLine[I]; }
  return Stage5DrawText (Gop, 96 + Row * 80, Line, 80, 220, 255);
}

// Six-character labels and two full UINT64 values fit in 47 characters.
STATIC EFI_STATUS FormatRecordedPair (CHAR8 *Out, UINTN Capacity,
  CONST CHAR8 *FirstLabel, UINT64 First, BOOLEAN FirstValid,
  CONST CHAR8 *SecondLabel, UINT64 Second, BOOLEAN SecondValid)
{
  STATIC CONST CHAR8 Hex[] = "0123456789ABCDEF";
  UINTN A = 0, B = 0, I, At = 0;
  if (Out == NULL || FirstLabel == NULL || SecondLabel == NULL) { return EFI_INVALID_PARAMETER; }
  while (A < 7 && FirstLabel[A] != 0) { A++; }
  while (B < 7 && SecondLabel[B] != 0) { B++; }
  if (A == 0 || B == 0 || A > 6 || B > 6 || Capacity <= A + B + 35) { return EFI_BAD_BUFFER_SIZE; }
  for (I = 0; I < A; I++) { Out[At++] = FirstLabel[I]; }
  Out[At++] = ' ';
  for (I = 0; I < 16; I++) { Out[At++] = FirstValid ? Hex[(First >> (4 * (15 - I))) & 15] : '-'; }
  Out[At++] = ' ';
  for (I = 0; I < B; I++) { Out[At++] = SecondLabel[I]; }
  Out[At++] = ' ';
  for (I = 0; I < 16; I++) { Out[At++] = SecondValid ? Hex[(Second >> (4 * (15 - I))) & 15] : '-'; }
  Out[At] = 0;
  return EFI_SUCCESS;
}

EFI_STATUS Stage5FormatRejectedLine (CHAR8 *Out, UINTN Capacity,
  CONST S7P_IRQ_EVIDENCE *E, UINTN Phase, UINTN Row)
{
  STATIC CONST CHAR8 *CONST Labels[] = {
    "EL", "MPIDR", "DAIF", "VBAR", "FREQ", "COUNT", "TCTL", "CVAL",
    "SRE", "CCTLR", "PMR", "BPR", "IGRP", "RPR", "DPIDR", "DTYPE",
    "DCTLR", "BSP", "RTYPE", "RCTL", "WAKER", "ENABLE", "PEND", "ACTIVE",
    "CONFIG", "PRIO", "DIIDR"
  };
  CONST S7P_IRQ_SNAPSHOT *S;
  CONST CHAR8 *Title;
  UINTN I, N;
  STATIC_ASSERT (ARRAY_SIZE (Labels) == S7pIrqSnapValid, "snapshot labels cover all 27 fields");
  if (Out == NULL || E == NULL || (Phase != 1 && Phase != 2) || Row >= 20) { return EFI_INVALID_PARAMETER; }
  if (E->Magic != S7P_IRQ_MAGIC || E->Version != S7P_IRQ_VERSION || E->Size != sizeof (*E) ||
      E->Outcome != S7pIrqRejected) { return EFI_COMPROMISED_DATA; }
  S = Phase == 1 ? &E->Before : &E->After;
  if (Row == 0) {
    Title = Phase == 1 ? "S5B PREPARE REJECT BEFORE - DASH UNREAD" : "S5B RUN REJECT AFTER - DASH UNREAD";
    for (N = 0; Title[N] != 0; N++) { }
    if (Capacity <= N) { return EFI_BAD_BUFFER_SIZE; }
    for (I = 0; I <= N; I++) { Out[I] = Title[I]; }
    return EFI_SUCCESS;
  }
  if (Row == 1) { return FormatRecordedPair (Out, Capacity, "PHASE", Phase, TRUE, "FAIL", E->FirstFailure, TRUE); }
  if (Row == 2) { return FormatRecordedPair (Out, Capacity, "BVALID", E->Before.Value[S7pIrqSnapValid], TRUE,
      "AVALID", E->After.Value[S7pIrqSnapValid], TRUE); }
  if (Row <= 16) {
    I = (Row - 3) * 2;
    return FormatRecordedPair (Out, Capacity, Labels[I], S->Value[I], (S->Value[S7pIrqSnapValid] & (1ULL << I)) != 0,
      I + 1 < S7pIrqSnapValid ? Labels[I + 1] : "FESR",
      I + 1 < S7pIrqSnapValid ? S->Value[I + 1] : E->FaultEsr,
      I + 1 < S7pIrqSnapValid ? (S->Value[S7pIrqSnapValid] & (1ULL << (I + 1))) != 0 : TRUE);
  }
  if (Row == 17) { return FormatRecordedPair (Out, Capacity, "BRK", E->BrkPassed, TRUE, "ABORT", E->AbortPassed, TRUE); }
  if (Row == 18) { return FormatRecordedPair (Out, Capacity, "DIRTY", E->DirtyMask, TRUE, "RESTOR", E->RestoreVerifiedMask, TRUE); }
  return FormatRecordedPair (Out, Capacity, "CLEAN", E->CleanupStatus, TRUE, "FAULTS", E->FaultCount, TRUE);
}
