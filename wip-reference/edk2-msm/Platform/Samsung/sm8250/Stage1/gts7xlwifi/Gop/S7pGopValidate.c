/** Pure bounds and saved-firmware cookie validation. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pGop.h"

EFI_STATUS S7pGopValidateCookie (CONST S7P_GOP_COOKIE *Cookie)
{
  UINT32 Words[4], Acc = 0xff, Value, I, Bit, Hint;
  if (Cookie == NULL) return EFI_INVALID_PARAMETER;
  if ((Cookie->Flags & 0xf0000000U) != 0xa0000000U ||
      (Cookie->Flags & ~0xa7f003ffU) != 0 || Cookie->Base != S7P_GOP_BASE ||
      Cookie->Reserved != 0 || Cookie->Magic != 0xdeadbeadU) return EFI_UNSUPPORTED;
  Words[0] = Cookie->Flags & ~0xffU; Words[1] = Cookie->Base;
  Words[2] = Cookie->Reserved; Words[3] = Cookie->Magic;
  // Exact DisplayDxe RVA 0x16a24 writer algorithm, checksum byte cleared.
  for (I = 0; I < 16; I++) {
    Value = (Acc ^ ((Words[I / 4] >> ((I % 4) * 8)) & 0xffU)) << 8;
    for (Bit = 0; Bit < 8; Bit++) {
      if ((Value & 0x8000U) != 0) Value ^= 0x1700U;
      Value <<= 1;
    }
    Acc = Value >> 8;
  }
  if ((UINT8)Acc != (UINT8)Cookie->Flags) return EFI_CRC_ERROR;
  Hint = Cookie->Flags & 0x07f00000U;
  if (Hint != 0 && (Hint < S7P_GOP_BYTES || Hint > 0x02400000U)) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}

STATIC BOOLEAN ScreenRect (UINTN X, UINTN Y, UINTN W, UINTN H)
{
  return X < S7P_GOP_WIDTH && Y < S7P_GOP_HEIGHT &&
    W <= S7P_GOP_WIDTH - X && H <= S7P_GOP_HEIGHT - Y;
}

EFI_STATUS S7pGopValidateBlt (UINTN Buffer, EFI_GRAPHICS_OUTPUT_BLT_OPERATION Op,
  UINTN Sx, UINTN Sy, UINTN Dx, UINTN Dy, UINTN W, UINTN H, UINTN Delta,
  S7P_GOP_BLT_PLAN *Plan)
{
  UINTN Bx = 0, By = 0, ColumnEnd, LastRow, End;
  if (Plan == NULL) return EFI_INVALID_PARAMETER;
  Plan->Delta = 0; Plan->BufferEnd = 0; Plan->FlushOffset = 0; Plan->FlushBytes = 0;
  if (W == 0 || H == 0 || (UINTN)Op >= EfiGraphicsOutputBltOperationMax)
    return EFI_INVALID_PARAMETER;
  if ((Op == EfiBltVideoToBltBuffer || Op == EfiBltVideoToVideo) &&
      !ScreenRect (Sx, Sy, W, H)) return EFI_INVALID_PARAMETER;
  if ((Op == EfiBltBufferToVideo || Op == EfiBltVideoFill || Op == EfiBltVideoToVideo) &&
      !ScreenRect (Dx, Dy, W, H)) return EFI_INVALID_PARAMETER;
  if (Op != EfiBltVideoToVideo && Buffer == 0) return EFI_INVALID_PARAMETER;
  if (Op == EfiBltVideoFill) {
    if (Buffer > MAX_UINTN - 4) return EFI_INVALID_PARAMETER;
    Plan->BufferEnd = 4;
  } else if (Op != EfiBltVideoToVideo) {
    Bx = (Op == EfiBltBufferToVideo) ? Sx : Dx;
    By = (Op == EfiBltBufferToVideo) ? Sy : Dy;
    // W/H already bounded by a video rectangle; validate buffer arithmetic
    // before upstream library's unchecked additions/multiplications.
    if (Bx > MAX_UINTN / 4 - W || By > MAX_UINTN - H) return EFI_INVALID_PARAMETER;
    ColumnEnd = (Bx + W) * 4;
    if (Delta == 0) Delta = W * 4;
    if (ColumnEnd > Delta) return EFI_INVALID_PARAMETER;
    LastRow = By + H - 1;
    if (LastRow > (MAX_UINTN - ColumnEnd) / Delta) return EFI_INVALID_PARAMETER;
    End = LastRow * Delta + ColumnEnd;
    if (Buffer > MAX_UINTN - End) return EFI_INVALID_PARAMETER;
    Plan->BufferEnd = End;
    Plan->Delta = Delta;
  }
  if (Op != EfiBltVideoToBltBuffer) {
    Plan->FlushOffset = Dy * S7P_GOP_STRIDE + Dx * 4;
    Plan->FlushBytes = (H - 1) * S7P_GOP_STRIDE + W * 4;
  }
  return EFI_SUCCESS;
}
