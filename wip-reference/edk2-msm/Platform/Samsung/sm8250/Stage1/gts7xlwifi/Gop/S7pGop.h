/** SM-T970 inherited framebuffer GOP candidate. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_GOP_H
#define S7P_GOP_H
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#define S7P_GOP_WIDTH 2800U
#define S7P_GOP_HEIGHT 1752U
#define S7P_GOP_STRIDE 11200U
#define S7P_GOP_BYTES 0x012B6A00U
#define S7P_GOP_MAP_BYTES 0x012B7000U
#define S7P_GOP_BASE 0x9C000000ULL
#define S7P_GOP_COOKIE_ADDRESS 0x146BFBA4ULL
typedef struct { UINT32 Flags, Base, Reserved, Magic; } S7P_GOP_COOKIE;
typedef struct {
  UINTN Delta;
  UINTN BufferEnd; // Exclusive byte offset; caller still owns buffer-size contract.
  UINTN FlushOffset;
  UINTN FlushBytes;
} S7P_GOP_BLT_PLAN;
EFI_STATUS S7pGopValidateCookie (CONST S7P_GOP_COOKIE *Cookie);
EFI_STATUS S7pGopValidateBlt (UINTN Buffer, EFI_GRAPHICS_OUTPUT_BLT_OPERATION Op,
  UINTN Sx, UINTN Sy, UINTN Dx, UINTN Dy, UINTN W, UINTN H, UINTN Delta,
  S7P_GOP_BLT_PLAN *Plan);
// Initialize only after a separately validated cookie and established mappings.
// The override pointer exists to allow host testing with ordinary allocated RAM.
EFI_STATUS S7pGopInitialize (VOID *FrameBuffer, EFI_GRAPHICS_OUTPUT_PROTOCOL **Gop);
VOID S7pGopUninitialize (VOID); // Only when uninstalled / installation failed.
VOID S7pGopPublishFrame (VOID); // ExitBootServices: clean only, no display writes.
#endif
