/** Inherited single-mode GOP; no display MMIO. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pGop.h"
#include <Library/ArmLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/FrameBufferBltLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL mGop;
STATIC EFI_GRAPHICS_OUTPUT_MODE_INFORMATION mInfo = {
  0, S7P_GOP_WIDTH, S7P_GOP_HEIGHT, PixelBlueGreenRedReserved8BitPerColor,
  { 0, 0, 0, 0 }, S7P_GOP_WIDTH
};
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE mMode;
STATIC FRAME_BUFFER_CONFIGURE *mConfigure;
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL *mScratch;
STATIC UINT8 *mFrameBuffer;
STATIC BOOLEAN mReady;

STATIC VOID Publish (UINTN Offset, UINTN Bytes)
{
  if (Bytes != 0) WriteBackDataCacheRange (mFrameBuffer + Offset, Bytes);
  ArmDataSynchronizationBarrier ();
}

VOID S7pGopPublishFrame (VOID)
{
  if (mReady) Publish (0, S7P_GOP_BYTES);
}

STATIC EFI_STATUS EFIAPI QueryMode (EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  UINT32 Mode, UINTN *Size, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info)
{
  if (This != &mGop || Size == NULL || Info == NULL) return EFI_INVALID_PARAMETER;
  *Size = 0; *Info = NULL;
  if (!mReady) return EFI_NOT_STARTED;
  if (Mode != 0) return EFI_INVALID_PARAMETER;
  *Info = AllocateCopyPool (sizeof (mInfo), &mInfo);
  if (*Info == NULL) return EFI_OUT_OF_RESOURCES;
  *Size = sizeof (mInfo);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI Blt (EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Buffer, EFI_GRAPHICS_OUTPUT_BLT_OPERATION Op,
  UINTN Sx, UINTN Sy, UINTN Dx, UINTN Dy, UINTN W, UINTN H, UINTN Delta)
{
  S7P_GOP_BLT_PLAN Plan;
  EFI_STATUS Status;
  EFI_TPL OldTpl;
  UINTN Row, Index, BufferBase = (UINTN)Buffer;
  VOID *Snapshot = NULL;
  UINTN OriginalPitch, BufferX, BufferY;
  union { UINT32 Alignment; EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel; } Fill;
  if (This != &mGop) return EFI_INVALID_PARAMETER;
  if (!mReady) return EFI_NOT_STARTED;
  Status = S7pGopValidateBlt (BufferBase, Op, Sx, Sy, Dx, Dy, W, H, Delta, &Plan);
  if (EFI_ERROR (Status)) return Status;
  if (Plan.BufferEnd != 0 && BufferBase < (UINTN)mFrameBuffer + S7P_GOP_BYTES &&
      BufferBase + Plan.BufferEnd > (UINTN)mFrameBuffer &&
      (BufferBase < (UINTN)mFrameBuffer ||
       BufferBase + Plan.BufferEnd > (UINTN)mFrameBuffer + S7P_GOP_BYTES))
    return EFI_INVALID_PARAMETER;
  // The GOP signature supplies no allocation length. Caller must own every
  // buffer byte in the validated span; arithmetic checks cannot prove that.
  // Snapshot overlapping external buffer operations before changing video.
  // This also makes aliasing well-defined despite upstream's row-at-a-time copy.
  if ((Op == EfiBltBufferToVideo || Op == EfiBltVideoToBltBuffer) &&
      BufferBase < (UINTN)mFrameBuffer + S7P_GOP_BYTES &&
      BufferBase + Plan.BufferEnd > (UINTN)mFrameBuffer) {
    Snapshot = AllocatePool (W * H * 4);
    if (Snapshot == NULL) return EFI_OUT_OF_RESOURCES;
  }
  OldTpl = gBS->RaiseTPL (TPL_NOTIFY); // Protect upstream shared line buffer.
  if (Op == EfiBltVideoFill) {
    CopyMem (&Fill.Pixel, Buffer, 4); // Upstream dereferences a UINT32 color.
    Status = FrameBufferBlt (mConfigure, &Fill.Pixel, Op, 0, 0, Dx, Dy, W, H, 0);
  } else if (Op == EfiBltVideoToVideo) {
    // Pinned upstream starts reverse copies one row too far. Avoid its
    // VideoToVideo branch; use two tested library operations per row.
    for (Index = 0, Status = EFI_SUCCESS; Index < H; Index++) {
      Row = (Dy > Sy) ? H - 1 - Index : Index;
      Status = FrameBufferBlt (mConfigure, mScratch, EfiBltVideoToBltBuffer,
        Sx, Sy + Row, 0, 0, W, 1, W * 4);
      if (RETURN_ERROR (Status)) break;
      Status = FrameBufferBlt (mConfigure, mScratch, EfiBltBufferToVideo,
        0, 0, Dx, Dy + Row, W, 1, W * 4);
      if (RETURN_ERROR (Status)) break;
    }
  } else if (Snapshot != NULL) {
    OriginalPitch = Plan.Delta;
    BufferX = (Op == EfiBltBufferToVideo) ? Sx : Dx;
    BufferY = (Op == EfiBltBufferToVideo) ? Sy : Dy;
    if (Op == EfiBltBufferToVideo) {
      for (Row = 0; Row < H; Row++) CopyMem ((UINT8 *)Snapshot + Row * W * 4,
        (UINT8 *)Buffer + (BufferY + Row) * OriginalPitch + BufferX * 4, W * 4);
      Status = FrameBufferBlt (mConfigure, Snapshot, Op, 0, 0, Dx, Dy, W, H, W * 4);
    } else {
      Status = FrameBufferBlt (mConfigure, Snapshot, Op, Sx, Sy, 0, 0, W, H, W * 4);
      if (!RETURN_ERROR (Status)) {
        for (Row = 0; Row < H; Row++) CopyMem (
          (UINT8 *)Buffer + (BufferY + Row) * OriginalPitch + BufferX * 4,
          (UINT8 *)Snapshot + Row * W * 4, W * 4);
        // Output buffer aliases the physical frame: publish the frame, too.
        Publish (0, S7P_GOP_BYTES);
      }
    }
  } else {
    Status = FrameBufferBlt (mConfigure, Buffer, Op, Sx, Sy, Dx, Dy, W, H, Plan.Delta);
  }
  // Publish even on a library error, which could follow partial writes.
  if (Plan.FlushBytes != 0) Publish (Plan.FlushOffset, Plan.FlushBytes);
  gBS->RestoreTPL (OldTpl);
  if (Snapshot != NULL) FreePool (Snapshot);
  return Status;
}

STATIC EFI_STATUS EFIAPI SetMode (EFI_GRAPHICS_OUTPUT_PROTOCOL *This, UINT32 Mode)
{
  union { UINT32 Alignment; EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel; } Black;
  if (This != &mGop) return EFI_INVALID_PARAMETER;
  if (!mReady) return EFI_NOT_STARTED;
  if (Mode != 0) return EFI_UNSUPPORTED;
  Black.Alignment = 0;
  // GOP SetMode clears the display, even when selecting its current mode.
  return Blt (This, &Black.Pixel, EfiBltVideoFill, 0, 0, 0, 0,
    S7P_GOP_WIDTH, S7P_GOP_HEIGHT, 0);
}

EFI_STATUS S7pGopInitialize (VOID *FrameBuffer, EFI_GRAPHICS_OUTPUT_PROTOCOL **Gop)
{
  UINTN Size = 0;
  RETURN_STATUS Status;
  if (Gop == NULL || FrameBuffer == NULL ||
      (UINTN)FrameBuffer > MAX_UINTN - S7P_GOP_BYTES) return EFI_INVALID_PARAMETER;
  *Gop = NULL;
  if (mReady) return EFI_ALREADY_STARTED;
  Status = FrameBufferBltConfigure (FrameBuffer, &mInfo, NULL, &Size);
  if (Status != RETURN_BUFFER_TOO_SMALL || Size == 0) return EFI_DEVICE_ERROR;
  mConfigure = AllocatePool (Size);
  mScratch = AllocatePool (S7P_GOP_STRIDE);
  if (mConfigure == NULL || mScratch == NULL) {
    S7pGopUninitialize (); return EFI_OUT_OF_RESOURCES;
  }
  Status = FrameBufferBltConfigure (FrameBuffer, &mInfo, mConfigure, &Size);
  if (RETURN_ERROR (Status)) { S7pGopUninitialize (); return Status; }
  mFrameBuffer = FrameBuffer;
  mMode.MaxMode = 1; mMode.Mode = 0; mMode.Info = &mInfo;
  mMode.SizeOfInfo = sizeof (mInfo);
  mMode.FrameBufferBase = (UINTN)FrameBuffer; mMode.FrameBufferSize = S7P_GOP_BYTES;
  mGop.QueryMode = QueryMode; mGop.SetMode = SetMode; mGop.Blt = Blt; mGop.Mode = &mMode;
  mReady = TRUE; *Gop = &mGop;
  return EFI_SUCCESS; // Preserve inherited pixels until explicit SetMode/Blt.
}

VOID S7pGopUninitialize (VOID)
{
  mReady = FALSE;
  if (mConfigure != NULL) FreePool (mConfigure);
  if (mScratch != NULL) FreePool (mScratch);
  mConfigure = NULL; mScratch = NULL; mFrameBuffer = NULL;
}
