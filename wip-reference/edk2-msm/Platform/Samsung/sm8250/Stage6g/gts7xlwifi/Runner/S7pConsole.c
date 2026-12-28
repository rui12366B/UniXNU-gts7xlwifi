/** Standard-console telemetry forwarding, no HII/font/GOP implementation.
  SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pConsole.h"
#include <Protocol/DevicePath.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#define NOINLINE __attribute__((noinline))
#define CALLER ((UINTN)__builtin_return_address(0))
STATIC S7P_CONSOLE_RECORD mRecord;
STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *mOriginal,mOut;
STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL mIn;
STATIC EFI_BOOT_SERVICES *mBs;
STATIC EFI_HANDLE mHandle;
STATIC EFI_EVENT mExitEvent;
STATIC BOOLEAN mReady,mGone;
#pragma pack(1)
STATIC struct { VENDOR_DEVICE_PATH Vendor; EFI_DEVICE_PATH_PROTOCOL End; } mPath={
 {{HARDWARE_DEVICE_PATH,HW_VENDOR_DP,{sizeof(VENDOR_DEVICE_PATH),0}},
 {0x56855e6e,0x1e86,0x4f10,{0x82,0x36,0xa0,0x81,0xbc,0xdd,0xee,0x01}}},
 {END_DEVICE_PATH_TYPE,END_ENTIRE_DEVICE_PATH_SUBTYPE,{sizeof(EFI_DEVICE_PATH_PROTOCOL),0}}};
#pragma pack()
STATIC VOID Inc(UINT64 *N){if(*N!=MAX_UINT64){(*N)++;}}
STATIC VOID Publish(VOID){MemoryFence();WriteBackDataCacheRange(&mRecord,sizeof(mRecord));}
STATIC UINT64 *Counter(UINTN Op)
{
 switch(Op){case S7pConReset:return &mRecord.ResetCalls;case S7pConOutput:return &mRecord.OutputCalls;
 case S7pConTest:return &mRecord.TestCalls;case S7pConQuery:return &mRecord.QueryCalls;
 case S7pConSetMode:return &mRecord.SetModeCalls;case S7pConSetAttribute:return &mRecord.SetAttributeCalls;
 case S7pConClear:return &mRecord.ClearCalls;case S7pConSetCursor:return &mRecord.CursorCalls;
 case S7pConEnableCursor:return &mRecord.EnableCursorCalls;case S7pConInputReset:return &mRecord.InputResetCalls;
 case S7pConReadKey:return &mRecord.InputReadCalls;case S7pConWaitNotify:return &mRecord.WaitNotifyCalls;
 default:return &mRecord.ExitBootCalls;}
}
STATIC VOID Log(UINTN Op,UINTN Phase,UINTN Caller,EFI_STATUS Status,UINTN A,UINTN B,UINTN C,CONST CHAR16 *Text)
{
 EFI_TPL Old=TPL_NOTIFY;S7P_CONSOLE_EVENT *E;UINTN I;
 if(!mGone){Old=mBs->RaiseTPL(TPL_NOTIFY);}
 mRecord.Sequence=(mRecord.Sequence&~1ULL)+1;
 if(Phase==1){Inc(Counter(Op));mRecord.LastCallerPc[Op-1]=Caller;}
 if(Phase==2){mRecord.LastStatus=Status;}
 if(Text!=NULL&&(UINTN)Text<=MAX_UINTN-S7P_CONSOLE_TEXT_PREFIX*sizeof(CHAR16)){
  for(I=0;I<S7P_CONSOLE_TEXT_PREFIX;I++){
   if(Text[I]==0){break;}mRecord.Text[mRecord.TextCount%1024]=Text[I];Inc(&mRecord.TextCount);
  }
  if(I==S7P_CONSOLE_TEXT_PREFIX){Inc(&mRecord.TextTruncations);}mRecord.TextWraps=mRecord.TextCount/1024;
 }
 E=&mRecord.Events[mRecord.EventCount%64];Inc(&mRecord.EventCount);
 E->Sequence=mRecord.EventCount;E->Method=Op;E->Phase=Phase;E->Status=Status;E->CallerPc=Caller;
 E->Arg0=A;E->Arg1=B;E->Arg2=C;mRecord.EventWraps=mRecord.EventCount/64;
 mRecord.Sequence++;Publish();if(!mGone){mBs->RestoreTPL(Old);}
}
STATIC EFI_STATUS Begin(VOID *This,VOID *Expected,UINTN Op,UINTN Caller,UINTN A,UINTN B,UINTN C,CONST CHAR16 *Text)
{
 EFI_STATUS S=EFI_SUCCESS;
 if(!mReady){return EFI_NOT_STARTED;}
 if(mGone){return EFI_UNSUPPORTED;}
 Log(Op,1,Caller,0,A,B,C,This==Expected?Text:NULL);
 if(This!=Expected){Inc(&mRecord.BadCalls);S=EFI_INVALID_PARAMETER;Log(Op,2,Caller,S,A,B,C,NULL);}
 return S;
}
STATIC EFI_STATUS End(UINTN Op,UINTN Caller,EFI_STATUS S,UINTN A,UINTN B,UINTN C)
{
 Log(Op,2,Caller,S,A,B,C,NULL);return S;
}
STATIC NOINLINE EFI_STATUS EFIAPI Reset(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,BOOLEAN Extended)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConReset,Pc,Extended,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->Reset(mOriginal,Extended);return End(S7pConReset,Pc,S,Extended,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Output(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,CHAR16 *String)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConOutput,Pc,(UINTN)String,0,0,String);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->OutputString(mOriginal,String);return End(S7pConOutput,Pc,S,(UINTN)String,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Test(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,CHAR16 *String)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConTest,Pc,(UINTN)String,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->TestString(mOriginal,String);return End(S7pConTest,Pc,S,(UINTN)String,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Query(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,UINTN Mode,UINTN *Columns,UINTN *Rows)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConQuery,Pc,Mode,(UINTN)Columns,(UINTN)Rows,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->QueryMode(mOriginal,Mode,Columns,Rows);return End(S7pConQuery,Pc,S,Mode,(UINTN)Columns,(UINTN)Rows);
}
STATIC NOINLINE EFI_STATUS EFIAPI SetMode(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,UINTN Mode)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConSetMode,Pc,Mode,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->SetMode(mOriginal,Mode);return End(S7pConSetMode,Pc,S,Mode,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Attribute(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,UINTN Value)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConSetAttribute,Pc,Value,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->SetAttribute(mOriginal,Value);return End(S7pConSetAttribute,Pc,S,Value,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI ClearScreen(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConClear,Pc,0,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->ClearScreen(mOriginal);return End(S7pConClear,Pc,S,0,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI Cursor(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,UINTN Column,UINTN Row)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConSetCursor,Pc,Column,Row,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->SetCursorPosition(mOriginal,Column,Row);return End(S7pConSetCursor,Pc,S,Column,Row,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI EnableCursor(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,BOOLEAN Visible)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mOut,S7pConEnableCursor,Pc,Visible,0,0,NULL);if(EFI_ERROR(S)){return S;}
 Inc(&mRecord.ForwardCalls);S=mOriginal->EnableCursor(mOriginal,Visible);return End(S7pConEnableCursor,Pc,S,Visible,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI InputReset(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,BOOLEAN Extended)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mIn,S7pConInputReset,Pc,Extended,0,0,NULL);if(EFI_ERROR(S)){return S;}
 // No physical device and no pending key queue to reset.
 return End(S7pConInputReset,Pc,EFI_SUCCESS,Extended,0,0);
}
STATIC NOINLINE EFI_STATUS EFIAPI ReadKey(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,EFI_INPUT_KEY *Key)
{
 UINTN Pc=CALLER;EFI_STATUS S=Begin(This,&mIn,S7pConReadKey,Pc,(UINTN)Key,0,0,NULL);if(EFI_ERROR(S)){return S;}
 // Never write caller's buffer without a real key; no injected scan codes.
 S=Key==NULL?EFI_INVALID_PARAMETER:EFI_NOT_READY;return End(S7pConReadKey,Pc,S,(UINTN)Key,0,0);
}
STATIC NOINLINE VOID EFIAPI WaitNotify(EFI_EVENT Event,VOID *Context)
{
 UINTN Pc=CALLER;(VOID)Context;if(!mReady||mGone){return;}
 Log(S7pConWaitNotify,1,Pc,0,(UINTN)Event,0,0,NULL);
 Log(S7pConWaitNotify,2,Pc,EFI_NOT_READY,(UINTN)Event,0,0,NULL);
 // Never SignalEvent: the source has no keys.
}
STATIC NOINLINE VOID EFIAPI ExitBoot(EFI_EVENT Event,VOID *Context)
{
 UINTN Pc=CALLER;(VOID)Context;mGone=TRUE;mRecord.BootServicesGone=1;mRecord.State=3;
 Log(S7pConExitBoot,1,Pc,0,(UINTN)Event,0,0,NULL);
 Log(S7pConExitBoot,2,Pc,EFI_SUCCESS,(UINTN)Event,0,0,NULL);
}
CONST S7P_CONSOLE_RECORD *S7pConsoleGetRecord(UINTN *Bytes)
{
 if(Bytes!=NULL){*Bytes=sizeof(mRecord);}return &mRecord;
}
STATIC BOOLEAN GopValid(EFI_GRAPHICS_OUTPUT_PROTOCOL *G)
{
 return G!=NULL&&G->Blt!=NULL&&G->QueryMode!=NULL&&G->SetMode!=NULL&&G->Mode!=NULL&&G->Mode->Info!=NULL&&
 G->Mode->MaxMode==1&&G->Mode->Mode==0&&G->Mode->SizeOfInfo>=sizeof(*G->Mode->Info)&&G->Mode->Info->Version==0&&
 G->Mode->Info->HorizontalResolution==2800&&G->Mode->Info->VerticalResolution==1752&&
 G->Mode->Info->PixelsPerScanLine==2800&&G->Mode->Info->PixelFormat==PixelBlueGreenRedReserved8BitPerColor&&
 G->Mode->FrameBufferBase==0x9c000000ULL&&G->Mode->FrameBufferSize==0x12b6a00;
}
EFI_STATUS S7pConsoleInstall(EFI_SYSTEM_TABLE *St,EFI_HANDLE ExistingHandle,EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Original,EFI_HANDLE GopHandle)
{
 EFI_STATUS S,C;VOID *Found=NULL;EFI_SYSTEM_TABLE Next;UINT32 Crc;BOOLEAN Installed=FALSE,Residual=FALSE;EFI_BOOT_SERVICES *Bs;
 if(mReady||mRecord.State!=0){return EFI_ALREADY_STARTED;}
 if(St==NULL||St->Hdr.HeaderSize!=sizeof(*St)||St->BootServices==NULL||ExistingHandle==NULL||GopHandle==NULL||Original==NULL||
 Original->Reset==NULL||Original->OutputString==NULL||Original->TestString==NULL||Original->QueryMode==NULL||Original->SetMode==NULL||
 Original->SetAttribute==NULL||Original->ClearScreen==NULL||Original->SetCursorPosition==NULL||Original->EnableCursor==NULL||Original->Mode==NULL||
 Original->Mode->MaxMode<1||Original->Mode->Mode<0||Original->Mode->Mode>=Original->Mode->MaxMode){return EFI_INVALID_PARAMETER;}
 Bs=St->BootServices;
 if(Bs->CreateEvent==NULL||Bs->CloseEvent==NULL||Bs->InstallMultipleProtocolInterfaces==NULL||Bs->UninstallMultipleProtocolInterfaces==NULL||
 Bs->HandleProtocol==NULL||Bs->CalculateCrc32==NULL||Bs->RaiseTPL==NULL||Bs->RestoreTPL==NULL){return EFI_UNSUPPORTED;}
 S=Bs->HandleProtocol(ExistingHandle,&gEfiSimpleTextOutProtocolGuid,&Found);if(EFI_ERROR(S)||Found!=Original){return EFI_UNSUPPORTED;}
 Found=NULL;S=Bs->HandleProtocol(GopHandle,&gEfiGraphicsOutputProtocolGuid,&Found);if(EFI_ERROR(S)||!GopValid(Found)){return EFI_UNSUPPORTED;}
 ZeroMem(&mRecord,sizeof(mRecord));mRecord.Magic=S7P_CONSOLE_MAGIC;mRecord.Version=1;mRecord.Size=sizeof(mRecord);mRecord.State=1;
 mBs=Bs;mOriginal=Original;mRecord.OriginalHandle=(UINTN)ExistingHandle;mRecord.OriginalConOut=(UINTN)Original;
 mRecord.OriginalMode=(UINTN)Original->Mode;mRecord.GopHandle=(UINTN)GopHandle;mRecord.GopProtocol=(UINTN)Found;mRecord.SystemTable=(UINTN)St;
 mOut.Reset=Reset;mOut.OutputString=Output;mOut.TestString=Test;mOut.QueryMode=Query;mOut.SetMode=SetMode;
 mOut.SetAttribute=Attribute;mOut.ClearScreen=ClearScreen;mOut.SetCursorPosition=Cursor;mOut.EnableCursor=EnableCursor;mOut.Mode=Original->Mode;
 mIn.Reset=InputReset;mIn.ReadKeyStroke=ReadKey;
 S=Bs->CreateEvent(EVT_NOTIFY_WAIT,TPL_NOTIFY,WaitNotify,NULL,&mIn.WaitForKey);if(EFI_ERROR(S)){goto Failure;}
 S=Bs->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES,TPL_NOTIFY,ExitBoot,NULL,&mExitEvent);if(EFI_ERROR(S)){goto Failure;}
 S=Bs->InstallMultipleProtocolInterfaces(&mHandle,&gEfiSimpleTextOutProtocolGuid,&mOut,&gEfiSimpleTextInProtocolGuid,&mIn,
 &gEfiDevicePathProtocolGuid,&mPath,NULL);if(EFI_ERROR(S)){goto Failure;}Installed=TRUE;
 // Compute the actual CRC on a complete temporary table before publishing it.
 CopyMem(&Next,St,sizeof(Next));Next.ConsoleOutHandle=mHandle;Next.ConOut=&mOut;
 Next.StandardErrorHandle=mHandle;Next.StdErr=&mOut;Next.ConsoleInHandle=mHandle;Next.ConIn=&mIn;Next.Hdr.CRC32=0;
 S=Bs->CalculateCrc32(&Next,sizeof(Next),&Crc);if(EFI_ERROR(S)){goto Failure;}
 Next.Hdr.CRC32=Crc;CopyMem(St,&Next,sizeof(Next));WriteBackDataCacheRange(St,sizeof(*St));MemoryFence();
 mRecord.WrapperHandle=(UINTN)mHandle;mRecord.ConOut=(UINTN)&mOut;mRecord.ConIn=(UINTN)&mIn;
 mRecord.WaitForKey=(UINTN)mIn.WaitForKey;mRecord.SystemTableCrc=Crc;
 mReady=TRUE;mRecord.Installed=1;mRecord.State=2;mRecord.InstallStatus=EFI_SUCCESS;Publish();return EFI_SUCCESS;
Failure:
 mRecord.InstallStatus=S;mRecord.State=255;
 if(Installed){C=Bs->UninstallMultipleProtocolInterfaces(mHandle,&gEfiSimpleTextOutProtocolGuid,&mOut,&gEfiSimpleTextInProtocolGuid,&mIn,
  &gEfiDevicePathProtocolGuid,&mPath,NULL);if(EFI_ERROR(C)){mRecord.CleanupStatus=C;Residual=TRUE;}}
 // A failed uninstall leaves live protocol pointers. Keep their event objects
 // valid; caller must stop instead of attempting to enter the Microsoft image.
 if(!Residual){
  if(mExitEvent!=NULL){C=Bs->CloseEvent(mExitEvent);if(EFI_ERROR(C)){mRecord.CleanupStatus=C;}}
  if(mIn.WaitForKey!=NULL){C=Bs->CloseEvent(mIn.WaitForKey);if(EFI_ERROR(C)){mRecord.CleanupStatus=C;}}
 }
 Publish();return S;
}
