/** Direct inherited framebuffer progress, based on physically used Stage6 font.
 * No panel/clock registers, allocations, boot/runtime services or CF record.
 * Input strings are target-owned constants or local bounded formatting buffers.
 * SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pEarlyProgress.h"
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include "font.inc"

#define FB_BASE 0x9C000000ULL
#define FB_WIDTH 2800U
#define FB_HEIGHT 1752U
#define FB_BYTES (FB_WIDTH * FB_HEIGHT * 4ULL)
#define COOKIE_ADDRESS 0x146BFBA4ULL
#define COLS 54U
#define SCALE 8U
#define X0 64U
#define Y0 96U
#define CELL_WIDTH 48U
#define CELL_HEIGHT 80U
#define PIXEL_HEIGHT 64U
#define VISIBLE_ROWS 5U
STATIC BOOLEAN mDrawing;

// Same saved DisplayDxe cookie acceptance/checksum algorithm as Stage1 GOP.
STATIC BOOLEAN CookieValid (VOID) {
  volatile CONST UINT32 *P=(volatile CONST UINT32 *)(UINTN)COOKIE_ADDRESS;
  UINT32 W[4], Flags, Hint, I, Bit, Value, Acc=0xFF;
  for (I=0;I<4;I++) W[I]=P[I];
  MemoryFence(); Flags=W[0];
  if ((Flags&0xF0000000U)!=0xA0000000U || (Flags&~0xA7F003FFU)!=0 ||
      W[1]!=FB_BASE || W[2]!=0 || W[3]!=0xDEADBEADU) return FALSE;
  W[0]&=~0xFFU;
  for (I=0;I<16;I++) {
    Value=(Acc^((W[I/4]>>((I%4)*8))&0xFFU))<<8;
    for (Bit=0;Bit<8;Bit++) { if ((Value&0x8000U)!=0) Value^=0x1700U; Value<<=1; }
    Acc=Value>>8;
  }
  Hint=Flags&0x07F00000U;
  return (UINT8)Acc==(UINT8)Flags &&
    (Hint==0 || (Hint>=FB_BYTES && Hint<=0x02400000U));
}

STATIC CONST GLYPH *Find (CHAR8 C) {
  UINTN I;
  if (C>='a' && C<='z') C=(CHAR8)(C-'a'+'A');
  if (C=='_') C='-';
  for (I=0;I<ARRAY_SIZE(mGlyphs);I++) if (mGlyphs[I].Ch==C) return &mGlyphs[I];
  return &mGlyphs[0]; // Unsupported punctuation is blank; never reads beyond font.
}

STATIC VOID DrawRow (UINTN Row, CONST CHAR8 *Text, UINT32 Color) {
  volatile UINT32 *P=(volatile UINT32 *)(UINTN)FB_BASE;
  CONST GLYPH *G; UINTN X,Y,R,C,U,V,I;
  Y=Y0+Row*CELL_HEIGHT;
  for (R=0;R<PIXEL_HEIGHT;R++) for (C=0;C<COLS*CELL_WIDTH;C++)
    P[(Y+R)*FB_WIDTH+X0+C]=0;
  if (Text!=NULL) for (I=0;I<COLS && Text[I]!=0;I++) {
    G=Find(Text[I]); X=X0+I*CELL_WIDTH;
    for (R=0;R<7;R++) for (C=0;C<5;C++) if ((G->Row[R]&(16U>>C))!=0)
      for (V=0;V<SCALE;V++) for (U=0;U<SCALE;U++)
        P[(Y+R*SCALE+V)*FB_WIDTH+X+C*SCALE+U]=Color;
  }
  // Validated dimensions bound this cache publication to the existing FB span.
  WriteBackDataCacheRange ((VOID *)(UINTN)(FB_BASE+Y*FB_WIDTH*4ULL),
                          PIXEL_HEIGHT*FB_WIDTH*4U);
}

VOID S7pEarlyProgressShow (CONST CHAR8 *Phase, CONST CHAR8 *Who,
                          CONST CHAR8 *Identity, CONST CHAR8 *Detail) {
  if (mDrawing) return;
  mDrawing=TRUE;
  if (CookieValid()) {
    DrawRow(0,"SAMSUNG FULL UEFI",0x00FFFFFF);
    DrawRow(1,Phase,0x00FFD040);
    DrawRow(2,Who,0x0050DCFF);
    DrawRow(3,Identity,0x0050DCFF);
    DrawRow(4,Detail,0x00FFFFFF);
    MemoryFence();
  }
  mDrawing=FALSE;
}

// S7P FAULT APPEND API BEGIN
// Append only rows below the original five-row status panel. Row19 ends at1680.
VOID S7pEarlyProgressAppendRow (UINTN Row, CONST CHAR8 *Text) {
  if (Row<VISIBLE_ROWS || Row>19U || mDrawing) return;
  mDrawing=TRUE;
  if (CookieValid()) {
    DrawRow(Row,Text,0x00FFFFFF);
    MemoryFence();
  }
  mDrawing=FALSE;
}
// S7P FAULT APPEND API END
