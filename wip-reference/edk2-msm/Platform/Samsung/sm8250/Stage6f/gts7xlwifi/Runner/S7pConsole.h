/** Bounded observation wrapper for the standard EDK2 GraphicsConsole.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_CONSOLE_H
#define S7P_CONSOLE_H
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextOut.h>
#define S7P_CONSOLE_MAGIC 0x314e4f4350375354ULL
#define S7P_CONSOLE_LOG_BYTES 8192U
#define S7P_CONSOLE_TEXT_PREFIX 256U
enum {
 S7pConReset=1,S7pConOutput,S7pConTest,S7pConQuery,S7pConSetMode,S7pConSetAttribute,
 S7pConClear,S7pConSetCursor,S7pConEnableCursor,S7pConInputReset,S7pConReadKey,
 S7pConWaitNotify,S7pConExitBoot
};
typedef struct {
 UINT64 Sequence,Method,Phase,Status,CallerPc,Arg0,Arg1,Arg2;
} S7P_CONSOLE_EVENT;
typedef struct {
 UINT64 Magic,Version,Size,State,Sequence;
 UINT64 OutputCalls,TestCalls,ResetCalls,QueryCalls,SetModeCalls,SetAttributeCalls;
 UINT64 ClearCalls,CursorCalls,EnableCursorCalls,InputResetCalls,InputReadCalls;
 UINT64 WaitNotifyCalls,ExitBootCalls,TextCount,TextWraps,EventCount,EventWraps;
 UINT64 LastStatus,OriginalHandle,OriginalConOut,OriginalMode,WrapperHandle;
 UINT64 GopHandle,GopProtocol,ConOut,ConIn,WaitForKey,SystemTable,SystemTableCrc;
 UINT64 Installed,BadCalls,TextTruncations,BootServicesGone,InstallStatus,CleanupStatus,ForwardCalls;
 UINT64 LastCallerPc[13];
 UINT64 ReservedHeader[64-54];
 S7P_CONSOLE_EVENT Events[64];
 CHAR16 Text[1024];
 UINT64 ReservedTail[192];
} S7P_CONSOLE_RECORD;
STATIC_ASSERT(sizeof(S7P_CONSOLE_EVENT)==64,"console event ABI");
STATIC_ASSERT(OFFSET_OF(S7P_CONSOLE_RECORD,Events)==512,"console header ABI");
STATIC_ASSERT(sizeof(S7P_CONSOLE_RECORD)==S7P_CONSOLE_LOG_BYTES,"console record ABI");
// ExistingConsole must be a real, initialized standard GraphicsConsole instance.
// Installs NEW owned handle with wrapper TextOut, no-key Input and vendor path.
// Never reinstalls/modifies the original console or GOP protocol/handle.
EFI_STATUS S7pConsoleInstall(EFI_SYSTEM_TABLE *SystemTable,EFI_HANDLE ExistingHandle,
 EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ExistingConsole,EFI_HANDLE GopHandle);
// Permanent owned static storage, not fixed CF023000. Does not clear its log.
CONST S7P_CONSOLE_RECORD *S7pConsoleGetRecord(UINTN *Bytes);
#endif
