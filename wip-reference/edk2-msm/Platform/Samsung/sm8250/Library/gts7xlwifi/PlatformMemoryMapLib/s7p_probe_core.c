#include "s7p_probe.h"

/* Reproduces saved DisplayDxe RVA 0x16a24 and its writer at 0x18714.
 * Serialize fields explicitly as little-endian, with checksum byte zero.
 * This routine is not a claim that a live cookie has been captured. */
S7P_U8
S7pCookieWriterChecksum(const S7P_COOKIE *Cookie)
{
  S7P_U32 Words[4];
  S7P_U32 Acc = 0xffU;
  S7P_U32 I;
  S7P_U32 Bit;
  S7P_U32 Value;
  S7P_U32 Byte;

  if (Cookie == 0) {
    return 0;
  }
  Words[0] = Cookie->Flags & ~0xffU;
  Words[1] = Cookie->Base;
  Words[2] = Cookie->Reserved;
  Words[3] = Cookie->Magic;
  for (I = 0; I < 16; ++I) {
    Byte = (Words[I / 4] >> ((I % 4) * 8)) & 0xffU;
    Value = (Acc ^ Byte) << 8;
    for (Bit = 0; Bit < 8; ++Bit) {
      if ((Value & 0x8000U) != 0) {
        Value ^= 0x1700U;
      }
      Value <<= 1;
    }
    Acc = Value >> 8;
  }
  return (S7P_U8)Acc;
}

S7P_PROBE_STATUS
S7pValidateCookie(const S7P_COOKIE *Cookie)
{
  S7P_U32 ConditionalSize;
  if (Cookie == 0) {
    return S7pProbeInvalidArgument;
  }
  if ((Cookie->Flags & 0xf0000000U) != 0xa0000000U) {
    return S7pProbeWrongVersion;
  }
  /* Only fields written by this exact saved firmware are accepted. */
  if ((Cookie->Flags & ~0xa7f003ffU) != 0) {
    return S7pProbeUnknownFlags;
  }
  if (Cookie->Base != (S7P_U32)S7P_FB_BASE_PA) {
    return S7pProbeWrongBase;
  }
  if (Cookie->Reserved != 0) {
    return S7pProbeNonzeroReserved;
  }
  if (Cookie->Magic != 0xdeadbeadU) {
    return S7pProbeWrongMagic;
  }
  if ((S7P_U8)Cookie->Flags != S7pCookieWriterChecksum(Cookie)) {
    return S7pProbeBadChecksum;
  }
  /* Zero size bits are legitimate: firmware only fills them when its SCM
   * ramdump-enabled query returns 1. Accept a hint up to XBL's entire
   * configured reservation, independently of our much smaller fixed writes.
   * The observed display handoff path subtracts 1 MiB, but rejecting the
   * configured size would impose an unnecessary assumption on other paths. */
  ConditionalSize = Cookie->Flags & 0x07f00000U;
  if (ConditionalSize != 0 &&
      (ConditionalSize < S7P_FB_PREFIX_BYTES ||
       ConditionalSize > S7P_FB_CONFIGURED_BYTES)) {
    return S7pProbeInvalidSize;
  }
  return S7pProbeOk;
}

S7P_PROBE_STATUS
S7pMakeWritePlan(const S7P_COOKIE *Cookie, S7P_WRITE_PLAN *Plan)
{
  S7P_PROBE_STATUS Status;
  const S7P_U32 BlockBytes = (S7P_FB_PREFIX_BYTES / 4U / 3U) * 4U;
  if (Plan == 0) {
    return S7pProbeInvalidArgument;
  }
  /* A rejected cookie leaves an explicitly unusable plan. */
  Plan->Base = 0;
  Plan->TotalBytes = 0;
  Plan->BlockCount = 0;
  Status = S7pValidateCookie(Cookie);
  if (Status != S7pProbeOk) {
    return Status;
  }
  Plan->Base = S7P_FB_BASE_PA;
  Plan->TotalBytes = S7P_FB_PREFIX_BYTES;
  Plan->BlockCount = S7P_COLOR_COUNT;
  Plan->Blocks[0].OffsetBytes = 0;
  Plan->Blocks[0].LengthBytes = BlockBytes;
  Plan->Blocks[0].Bgrx = 0x00ff00ffU; /* magenta: B,G,R,reserved = ff,00,ff,00 */
  Plan->Blocks[1].OffsetBytes = BlockBytes;
  Plan->Blocks[1].LengthBytes = BlockBytes;
  Plan->Blocks[1].Bgrx = 0x0000ff00U; /* green */
  Plan->Blocks[2].OffsetBytes = 2U * BlockBytes;
  Plan->Blocks[2].LengthBytes = S7P_FB_PREFIX_BYTES - 2U * BlockBytes;
  Plan->Blocks[2].Bgrx = 0x0000ffffU; /* cyan */
  return S7pProbeOk;
}
