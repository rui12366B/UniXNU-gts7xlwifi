#ifndef S7P_FULLSCREEN_PROBE_H
#define S7P_FULLSCREEN_PROBE_H

#ifdef S7P_FS_EDK2
#include <Base.h>
typedef UINT8 S7P_FS_U8;
typedef UINT32 S7P_FS_U32;
typedef UINT64 S7P_FS_U64;
#else
#include <stdint.h>
typedef uint8_t S7P_FS_U8;
typedef uint32_t S7P_FS_U32;
typedef uint64_t S7P_FS_U64;
#endif

#define S7P_FS_IMEM_COOKIE_PA ((S7P_FS_U64)0x146bfba4ULL)
#define S7P_FS_IMEM_PAGE_PA ((S7P_FS_U64)0x146bf000ULL)
#define S7P_FS_FB_BASE_PA ((S7P_FS_U64)0x9c000000ULL)
/* XBL Display Reserved is 36 MiB; its cont_splash handoff is 35 MiB. */
#define S7P_FS_FB_CONFIGURED_BYTES ((S7P_FS_U32)0x02400000U)
#define S7P_FS_FB_RESERVED_BYTES ((S7P_FS_U32)0x02300000U)
#define S7P_FS_WIDTH 2800U
#define S7P_FS_HEIGHT 1752U
#define S7P_FS_PIXEL_BYTES 4U
#define S7P_FS_STRIDE_BYTES 11200U
#define S7P_FS_FRAME_BYTES ((S7P_FS_U32)0x012b6a00U)
#define S7P_FS_FB_MAP_BYTES ((S7P_FS_U32)0x012b7000U)
#define S7P_FS_COLOR_COUNT 3U

/* The planner is specific to the saved S6TUUM3 firmware mode, not a generic GOP. */
typedef char S7pFsGeometryMustMatch[
  (S7P_FS_STRIDE_BYTES == S7P_FS_WIDTH * S7P_FS_PIXEL_BYTES &&
   S7P_FS_FRAME_BYTES == S7P_FS_STRIDE_BYTES * S7P_FS_HEIGHT &&
   S7P_FS_HEIGHT % S7P_FS_COLOR_COUNT == 0 &&
   S7P_FS_FRAME_BYTES <= S7P_FS_FB_RESERVED_BYTES &&
   S7P_FS_FB_MAP_BYTES == ((S7P_FS_FRAME_BYTES + 4095U) & ~4095U) &&
   S7P_FS_FB_MAP_BYTES <= S7P_FS_FB_RESERVED_BYTES) ? 1 : -1];

typedef struct {
  S7P_FS_U32 Flags;
  S7P_FS_U32 Base;
  S7P_FS_U32 Reserved;
  S7P_FS_U32 Magic;
} S7P_FS_COOKIE;

typedef enum {
  S7pFsProbeOk = 0,
  S7pFsProbeInvalidArgument,
  S7pFsProbeWrongVersion,
  S7pFsProbeUnknownFlags,
  S7pFsProbeWrongBase,
  S7pFsProbeNonzeroReserved,
  S7pFsProbeWrongMagic,
  S7pFsProbeBadChecksum,
  S7pFsProbeInvalidSize
} S7P_FS_PROBE_STATUS;

typedef struct {
  S7P_FS_U32 OffsetBytes;
  S7P_FS_U32 LengthBytes;
  S7P_FS_U32 Bgrx;
} S7P_FS_COLOR_BLOCK;

typedef struct {
  S7P_FS_U64 Base;
  S7P_FS_U32 TotalBytes;
  S7P_FS_U32 BlockCount;
  S7P_FS_COLOR_BLOCK Blocks[S7P_FS_COLOR_COUNT];
} S7P_FS_WRITE_PLAN;

typedef enum {
  S7pFsVisualNotAttempted = 0,
  S7pFsVisualAttempted = 1,
  S7pFsVisualCookieAccepted = 2,
  S7pFsVisualInvalidCookie = 3,
  S7pFsVisualBufferFlushed = 4
} S7P_FS_VISUAL_STATE;

/* Exactly 64 bytes, intended for the caller's reserved RAM marker + 64.
 * BufferFlushed means CPU stores/cache maintenance completed, not panel visibility. */
typedef struct {
  S7P_FS_U32 Magic;
  S7P_FS_U32 Version;
  S7P_FS_U32 State;
  S7P_FS_U32 ValidationStatus;
  S7P_FS_U32 PlannedBytes;
  S7P_FS_U32 BytesWritten;
  S7P_FS_COOKIE Cookie;
  S7P_FS_U32 Width;
  S7P_FS_U32 Height;
  S7P_FS_U32 StrideBytes;
  S7P_FS_U32 PixelBytes;
  S7P_FS_U32 Reserved[2];
} S7P_FS_PROBE_RECORD;
typedef char S7pFsRecordMustBe64Bytes[(sizeof(S7P_FS_PROBE_RECORD) == 64) ? 1 : -1];

/* Pure functions: neither reads nor writes any physical address. */
S7P_FS_U8 S7pFsCookieWriterChecksum(const S7P_FS_COOKIE *Cookie);
S7P_FS_PROBE_STATUS S7pFsValidateCookie(const S7P_FS_COOKIE *Cookie);
S7P_FS_PROBE_STATUS S7pFsMakeWritePlan(const S7P_FS_COOKIE *Cookie, S7P_FS_WRITE_PLAN *Plan);

/* EDK2 target-only entry; caller must establish the mappings described in README. */
#ifdef S7P_FS_EDK2
S7P_FS_PROBE_STATUS S7pFsShowFinalCheckpoint(S7P_FS_PROBE_RECORD *Record);
#endif

#endif
