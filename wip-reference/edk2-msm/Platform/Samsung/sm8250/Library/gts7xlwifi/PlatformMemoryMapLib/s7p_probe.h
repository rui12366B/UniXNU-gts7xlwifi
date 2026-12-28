#ifndef S7P_PROBE_H
#define S7P_PROBE_H

#ifdef S7P_PROBE_EDK2
#include <Base.h>
typedef UINT8 S7P_U8;
typedef UINT32 S7P_U32;
typedef UINT64 S7P_U64;
#else
#include <stdint.h>
typedef uint8_t S7P_U8;
typedef uint32_t S7P_U32;
typedef uint64_t S7P_U64;
#endif

#define S7P_IMEM_COOKIE_PA ((S7P_U64)0x146bfba4ULL)
#define S7P_IMEM_PAGE_PA ((S7P_U64)0x146bf000ULL)
#define S7P_FB_BASE_PA ((S7P_U64)0x9c000000ULL)
/* XBL Display Reserved is 36 MiB; its cont_splash handoff is 35 MiB. */
#define S7P_FB_CONFIGURED_BYTES ((S7P_U32)0x02400000U)
#define S7P_FB_RESERVED_BYTES ((S7P_U32)0x02300000U)
#define S7P_FB_PREFIX_BYTES ((S7P_U32)0x00040000U)
#define S7P_COLOR_COUNT 3U

typedef struct {
  S7P_U32 Flags;
  S7P_U32 Base;
  S7P_U32 Reserved;
  S7P_U32 Magic;
} S7P_COOKIE;

typedef enum {
  S7pProbeOk = 0,
  S7pProbeInvalidArgument,
  S7pProbeWrongVersion,
  S7pProbeUnknownFlags,
  S7pProbeWrongBase,
  S7pProbeNonzeroReserved,
  S7pProbeWrongMagic,
  S7pProbeBadChecksum,
  S7pProbeInvalidSize
} S7P_PROBE_STATUS;

typedef struct {
  S7P_U32 OffsetBytes;
  S7P_U32 LengthBytes;
  S7P_U32 Bgrx;
} S7P_COLOR_BLOCK;

typedef struct {
  S7P_U64 Base;
  S7P_U32 TotalBytes;
  S7P_U32 BlockCount;
  S7P_COLOR_BLOCK Blocks[S7P_COLOR_COUNT];
} S7P_WRITE_PLAN;

typedef enum {
  S7pVisualNotAttempted = 0,
  S7pVisualAttempted = 1,
  S7pVisualCookieAccepted = 2,
  S7pVisualInvalidCookie = 3,
  S7pVisualBufferFlushed = 4
} S7P_VISUAL_STATE;

/* Exactly 64 bytes, intended for the caller's reserved RAM marker + 64.
 * BufferFlushed means CPU stores/cache maintenance completed, not panel visibility. */
typedef struct {
  S7P_U32 Magic;
  S7P_U32 Version;
  S7P_U32 State;
  S7P_U32 ValidationStatus;
  S7P_U32 PlannedBytes;
  S7P_U32 BytesWritten;
  S7P_COOKIE Cookie;
  S7P_U32 Reserved[6];
} S7P_PROBE_RECORD;
typedef char S7pRecordMustBe64Bytes[(sizeof(S7P_PROBE_RECORD) == 64) ? 1 : -1];

/* Pure functions: neither reads nor writes any physical address. */
S7P_U8 S7pCookieWriterChecksum(const S7P_COOKIE *Cookie);
S7P_PROBE_STATUS S7pValidateCookie(const S7P_COOKIE *Cookie);
S7P_PROBE_STATUS S7pMakeWritePlan(const S7P_COOKIE *Cookie, S7P_WRITE_PLAN *Plan);

/* EDK2 target-only entry; caller must establish the mappings described in README. */
#ifdef S7P_PROBE_EDK2
S7P_PROBE_STATUS S7pShowFinalCheckpoint(S7P_PROBE_RECORD *Record);
#endif

#endif
