/** Direct output remains callable after CPU publication/fail-stop. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage6Common.h"
#include <Library/BaseLib.h>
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


STATIC BOOLEAN mFrameValidated;
S6_RECORD *S6Record(VOID){return (S6_RECORD *)(UINTN)S6_ADDRESS;}
VOID S6Publish(UINT64 Stage,EFI_STATUS Status)
{
 S6_RECORD *R=S6Record();R->Magic=0;R->Sequence=(R->Sequence&~1ULL)+1;
 if(Stage==255&&R->FailureStage==0){R->FailureStage=R->Stage;}R->Stage=Stage;R->Status=Status;
 MemoryFence();R->Magic=S6_MAGIC;R->Sequence++;WriteBackDataCacheRange(R,sizeof(*R));
}
EFI_STATUS S6ValidateGop(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
 if(Gop==NULL||Gop->Mode==NULL||Gop->Mode->Info==NULL||Gop->Mode->MaxMode!=1||Gop->Mode->Mode!=0||
 Gop->Mode->SizeOfInfo<sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION)||Gop->Mode->Info->Version!=0||
 Gop->Mode->Info->HorizontalResolution!=S6_WIDTH||Gop->Mode->Info->VerticalResolution!=S6_HEIGHT||
 Gop->Mode->Info->PixelsPerScanLine!=S6_WIDTH||Gop->Mode->Info->PixelFormat!=PixelBlueGreenRedReserved8BitPerColor||
 Gop->Mode->FrameBufferBase!=S6_FB_ADDRESS||Gop->Mode->FrameBufferSize!=S6_FB_BYTES){return EFI_COMPROMISED_DATA;}
 mFrameValidated=TRUE;return EFI_SUCCESS;
}
STATIC CONST GLYPH *Find(CHAR8 C){UINTN I;for(I=0;I<ARRAY_SIZE(mGlyphs);I++){if(mGlyphs[I].Ch==C){return &mGlyphs[I];}}return NULL;}
VOID S6Clear(VOID)
{
 UINTN I;volatile UINT32 *P=(volatile UINT32 *)(UINTN)S6_FB_ADDRESS;
 if(!mFrameValidated){return;}for(I=0;I<S6_FB_BYTES/4;I++){P[I]=0;}MemoryFence();
}
EFI_STATUS S6Text(UINTN Row,CONST CHAR8 *Text,UINT8 Red,UINT8 Green,UINT8 Blue)
{
 UINTN L,I,Y,R,C,U,V;UINT32 Color=((UINT32)Red<<16)|((UINT32)Green<<8)|Blue;
 volatile UINT32 *P=(volatile UINT32 *)(UINTN)S6_FB_ADDRESS;CONST GLYPH *G;
 if(!mFrameValidated||Text==NULL||Row>19){return EFI_INVALID_PARAMETER;}
 for(L=0;L<49&&Text[L];L++){if(Find(Text[L])==NULL){return EFI_UNSUPPORTED;}}
 if(L==49){return EFI_BAD_BUFFER_SIZE;}Y=96+Row*80;
 for(R=0;R<64;R++){for(C=0;C<2352;C++){P[(Y+R)*S6_WIDTH+64+C]=0;}}
 for(I=0;I<L;I++){G=Find(Text[I]);for(R=0;R<7;R++){for(C=0;C<5;C++){
  if(!(G->Row[R]&(16U>>C))){continue;}
  for(V=0;V<8;V++){for(U=0;U<8;U++){P[(Y+R*8+V)*S6_WIDTH+64+I*48+C*8+U]=Color;}}
 }}}
 MemoryFence();return EFI_SUCCESS;
}
STATIC CONST CHAR8 mHex[]="0123456789ABCDEF";
STATIC BOOLEAN Append(CHAR8 *Out,UINTN *N,CONST CHAR8 *Label,UINT64 Value,UINTN Digits)
{
 UINTN I;while(*Label){if(*N>=48){return FALSE;}Out[(*N)++]=*Label++;}
 if(*N+1+Digits>48){return FALSE;}Out[(*N)++]=' ';
 for(I=0;I<Digits;I++){Out[(*N)++]=mHex[(Value>>(4*(Digits-1-I)))&15];}Out[*N]=0;return TRUE;
}
EFI_STATUS S6Hex(UINTN Row,CONST CHAR8 *Label,UINT64 Value)
{
 CHAR8 T[49];UINTN N=0;if(Label==NULL||!Append(T,&N,Label,Value,16)){return EFI_BAD_BUFFER_SIZE;}
 return S6Text(Row,T,80,220,255);
}
EFI_STATUS S6Pair(UINTN Row,CONST CHAR8 *First,UINT32 A,CONST CHAR8 *Second,UINT32 B)
{
 CHAR8 T[49];UINTN N=0;if(First==NULL||Second==NULL||!Append(T,&N,First,A,8)||N>=48){return EFI_BAD_BUFFER_SIZE;}
 T[N++]=' ';if(!Append(T,&N,Second,B,8)){return EFI_BAD_BUFFER_SIZE;}
 return S6Text(Row,T,80,220,255);
}
