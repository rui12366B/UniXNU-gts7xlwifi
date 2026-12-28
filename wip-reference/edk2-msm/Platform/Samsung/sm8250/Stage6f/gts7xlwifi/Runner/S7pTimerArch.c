/** @file Bounded resident PPI27 Timer Architectural Protocol, BSP only.
 SPDX-License-Identifier: BSD-2-Clause-Patent **/
#include "S7pTimerInternal.h"
#define GD 0x17A00000ULL
#define GR 0x17A60000ULL
#define GR_END 0x17B60000ULL
#define SGI (GR+0x10000ULL)
#define PPI (1ULL<<27)
#define EN (SGI+0x100ULL)
#define PEND (SGI+0x200ULL)
#define ACTIVE (SGI+0x300ULL)
#define CFG (SGI+0xC04ULL)
#define PRIORITY (SGI+0x400ULL+27)
#define SNAP_ALL ((1ULL<<S7pIrqSnapValid)-1)
#define D 10000000ULL
S7P_TIMER_ACCESS S7pTimerAccessState;
STATIC S7P_TIMER_RECORD *mT;
STATIC EFI_CPU_ARCH_PROTOCOL *mCpu;
STATIC EFI_BOOT_SERVICES *mBs;
STATIC S7P_TIMER_FATAL_SINK mSink;
STATIC EFI_TIMER_NOTIFY mNotify;
STATIC EFI_TIMER_ARCH_PROTOCOL mTimer;
STATIC BOOLEAN mBusy,mInIrq,mOwned,mPermit,mGates,mEverArmed,mSelfTesting;
STATIC UINT64 mPeriod,mTicks,mCompare,mGeneration,mLastNotify,mCarry;

STATIC VOID Zero(VOID *P,UINTN N){volatile UINT8 *B=P;while(N--!=0)*B++=0;}
STATIC VOID Barrier(VOID){
#ifndef S7P_TIMER_HOST_TEST
 __asm__ __volatile__("dsb sy\n\tisb":::"memory");
#endif
}
STATIC VOID Fail(UINT64 E){if(mT!=NULL && mT->FirstFailure==0)mT->FirstFailure=E;}
BOOLEAN S7pTimerAccessAddressAllowed(UINT64 Op,UINT64 A){
 UINT64 Offset;
 if(Op==TimerOpUnmapped)return A==0x40000000ULL;
 if(Op==TimerOpBrk || (Op>=TimerOpEl && Op<=TimerOpRpr) ||
    (Op>=TimerOpSetCtl && Op<=TimerOpSetGroup) || Op==TimerOpIar || Op==TimerOpEoi)return A==0;
 if(Op==TimerOpStore32)return A==GD || A==SGI+0x100 || A==SGI+0x180;
 if(Op==TimerOpLoad8)return A==PRIORITY;
 if(Op==TimerOpLoad64)return A>=GR+8 && A<GR_END && (A-GR-8)%0x20000==0;
 if(Op!=TimerOpLoad32)return FALSE;
 if(A==GD || A==GD+4 || A==GD+8 || A==GD+0xFFE8 || A==GR+0x14 ||
    A==PEND || A==CFG)return TRUE;
 if(((A>=GD+0x104 && A<GD+0x100+4*S7P_IRQ_MAX_SPI_WORDS) ||
     (A>=GD+0x304 && A<GD+0x300+4*S7P_IRQ_MAX_SPI_WORDS)) && (A&3)==0)return TRUE;
 if(A<GR || A>=GR_END)return FALSE;
 Offset=(A-GR)%0x20000;
 return Offset==0 || Offset==0x10100 || Offset==0x10300;
}
STATIC BOOLEAN Read(UINT64 Op,UINT64 A,UINT64 *V){
 mT->PendingOperation=Op;
 if(!S7pTimerAccessAddressAllowed(Op,A)){Fail(S7pTimerAdmission);return FALSE;}
 if(!S7pTimerAccess(Op,A,V)){if(!mSelfTesting)Fail(S7pTimerAccessFault);return FALSE;}
 mT->PendingOperation=0;return TRUE;
}
STATIC BOOLEAN Load(UINT64 A,UINT64 *V){return Read(TimerOpLoad32,A,V);}
STATIC BOOLEAN Count(UINT64 *V){mT->CounterReads++;return Read(TimerOpCount,0,V);}
STATIC BOOLEAN Delta(UINT64 Now,UINT64 Then,UINT64 *Value){*Value=Now-Then;return *Value<(1ULL<<63);}
STATIC BOOLEAN Mul(UINT64 A,UINT64 B,UINT64 *C){if(B!=0 && A>MAX_UINT64/B)return FALSE;*C=A*B;return TRUE;}
STATIC BOOLEAN Add(UINT64 A,UINT64 B,UINT64 *C){if(A>MAX_UINT64-B)return FALSE;*C=A+B;return TRUE;}
BOOLEAN S7pTimerQuantize(UINT64 Request,UINT64 F,UINT64 *Ticks,UINT64 *Reported){
 UINT64 Q,R,A,B,C;
 if(Request==0 || F==0 || F>1000000000ULL || Ticks==NULL || Reported==NULL)return FALSE;
 if(Request<S7P_TIMER_MIN_PERIOD)Request=S7P_TIMER_MIN_PERIOD;
 Q=Request/D;R=Request%D;
 if(!Mul(Q,F,&A) || !Mul(R,F,&B))return FALSE;
 C=B/D+(B%D!=0);
 if(!Add(A,C,Ticks) || *Ticks==0 || *Ticks>=(1ULL<<63))return FALSE;
 Q=*Ticks/F;R=*Ticks%F;
 if(!Mul(Q,D,&A) || !Mul(R,D,&B) || !Add(A,B/F+(B%F!=0),Reported))return FALSE;
 return *Reported>=Request;
}
BOOLEAN S7pTimerElapsed100ns(UINT64 DT,UINT64 F,UINT64 Carry,UINT64 *Duration,UINT64 *Remainder){
 UINT64 A,B;
 if(F==0 || F>1000000000ULL || Carry>=F || DT>=(1ULL<<63) || Duration==NULL || Remainder==NULL)return FALSE;
 if(!Mul(DT/F,D,&A) || !Mul(DT%F,D,&B) || !Add(B,Carry,&B) || !Add(A,B/F,Duration))return FALSE;
 *Remainder=B%F;return TRUE;
}
BOOLEAN EFIAPI S7pTimerRecoverFault(EFI_SYSTEM_CONTEXT_AARCH64 *F){
 S7P_TIMER_ACCESS *A=&S7pTimerAccessState;UINT64 Iss,Dfsc,Write,Sas,Sf;
 if(mT==NULL || F==NULL || A->Active!=1 || !S7pTimerAccessAddressAllowed(A->Operation,A->Address) || A->RecoveryPc!=(UINTN)S7pTimerAccessFailure ||
    A->FaultPc!=S7pTimerExpectedFaultPc(A->Operation) || A->FaultPc==0 ||
    F->ELR!=A->FaultPc || (F->SPSR&0x35F)!=0x345)return FALSE;
 if(A->Operation==TimerOpBrk){if(F->ESR!=0xF2007362ULL)return FALSE;}
 else if((A->Operation>=TimerOpEl && A->Operation<=TimerOpRpr) ||
         (A->Operation>=TimerOpSetCtl && A->Operation<=TimerOpSetGroup) ||
         A->Operation==TimerOpIar || A->Operation==TimerOpEoi){if(F->ESR!=0x02000000ULL)return FALSE;}
 else {
  if(!(A->Operation==TimerOpUnmapped || A->Operation==TimerOpLoad32 || A->Operation==TimerOpLoad64 ||
       A->Operation==TimerOpLoad8 || A->Operation==TimerOpStore32))return FALSE;
  if((F->ESR>>26)!=0x25 || (F->ESR&(1ULL<<25))==0 || F->FAR!=A->Address)return FALSE;
  Iss=F->ESR&0x1FFFFFF;Dfsc=Iss&63;Write=A->Operation==TimerOpStore32;
  if(((Iss>>6)&1)!=Write || (Iss&((1ULL<<7)|(1ULL<<8)|(1ULL<<10)|(3ULL<<11)))!=0)return FALSE;
  if(A->Operation==TimerOpUnmapped){
   if(A->Address!=0x40000000ULL || Dfsc<4 || Dfsc>7 || (Iss&(1ULL<<9))!=0)return FALSE;
  } else if(!(((Dfsc>=4 && Dfsc<=15)||Dfsc==0x10) && ((Iss&(1ULL<<9))==0 || Dfsc==0x10)))return FALSE;
  if((Iss&(1ULL<<24))!=0){
   Sas=A->Operation==TimerOpLoad64?3:A->Operation==TimerOpLoad8?0:2;Sf=A->Operation==TimerOpLoad64;
   if(((Iss>>22)&3)!=Sas || ((Iss>>21)&1)!=0 || ((Iss>>16)&31)!=16 ||
      ((Iss>>15)&1)!=Sf || (Iss&((1ULL<<14)|(1ULL<<13)))!=0)return FALSE;
  } else if((Iss&0x00FFE000ULL)!=0)return FALSE;
 }
 mT->AccessFaults++;mT->FaultEsr=F->ESR;mT->FaultElr=F->ELR;mT->FaultFar=F->FAR;
 mT->FaultOperation=A->Operation;mT->FaultAddress=A->Address;mT->RecoveryPc=A->RecoveryPc;
 F->ELR=A->RecoveryPc;A->Active=0;return TRUE;
}
STATIC BOOLEAN Poll(UINT64 Address,UINT64 Mask,UINT64 Want){
 UINT64 Start,Last,Now,V,Elapsed,I,Stall=0;
 if(!Count(&Start))return FALSE;
 Last=Start;
 for(I=0;I<S7P_IRQ_POLL_LIMIT;I++){
  mT->ClearReads++;
  if(!Load(Address,&V) || !Count(&Now) || !Delta(Now,Start,&Elapsed)){Fail(S7pTimerCounter);return FALSE;}
  if(Elapsed>=mT->BudgetTicks){Fail(S7pTimerPollBound);return FALSE;}
  if((V&Mask)==Want)return TRUE;
  Stall=Now==Last?Stall+1:0;Last=Now;mT->StagnantReads=Stall;
  if(Stall>=S7P_IRQ_STAGNANT_LIMIT){Fail(S7pTimerCounter);return FALSE;}
 }
 Fail(S7pTimerPollBound);return FALSE;
}
STATIC BOOLEAN Write(UINT64 Op,UINT64 Address,UINT64 Value,UINT64 ReadOp,UINT64 ReadAddress,UINT64 Mask,UINT64 Expected){
 UINT64 V=Value;
 if(!S7pTimerAccessAddressAllowed(Op,Address)){Fail(S7pTimerAdmission);return FALSE;}
 mT->WriteAttempts++;mT->PendingOperation=Op;
 if(Op==TimerOpSetCtl)mT->ControlWrites++;else if(Op==TimerOpSetCval)mT->CompareWrites++;
 else if(Op==TimerOpSetGroup)mT->CpuGroupWrites++;
 else if(Op==TimerOpStore32){if(Address==GD)mT->DistGroupWrites++;else mT->PpiWrites++;}
 if(!S7pTimerAccess(Op,Address,&V)){Fail(S7pTimerAccessFault);return FALSE;}
 if(!Read(ReadOp,ReadAddress,&V) || (V&Mask)!=Expected){Fail(S7pTimerReadback);return FALSE;}
 mT->WriteReadbacks++;mT->PendingOperation=0;return TRUE;
}
STATIC BOOLEAN Ctl(UINT64 V){return Write(TimerOpSetCtl,0,V,TimerOpCtl,0,3,V);}
STATIC BOOLEAN Cval(UINT64 V){return Write(TimerOpSetCval,0,V,TimerOpCval,0,MAX_UINT64,V);}
STATIC BOOLEAN Ppi(BOOLEAN On){return Write(TimerOpStore32,SGI+(On?0x100:0x180),PPI,TimerOpLoad32,SGI+0x100,MAX_UINT64,On?PPI:0);}
STATIC BOOLEAN CpuGroup(BOOLEAN On){return Write(TimerOpSetGroup,0,On?1:0,TimerOpIgrpen,0,MAX_UINT64,On?1:0);}
STATIC BOOLEAN Dist(BOOLEAN On){
 UINT64 V;
 if(!Poll(GD,1ULL<<31,0) || !Load(GD,&V) || (V&~2ULL)!=0x10){Fail(S7pTimerReadback);return FALSE;}
 return Write(TimerOpStore32,GD,On?0x12:0x10,TimerOpLoad32,GD,MAX_UINT64,On?0x12:0x10) && Poll(GD,1ULL<<31,0);
}

STATIC BOOLEAN Snapshot (S7P_IRQ_SNAPSHOT *S)
{
  STATIC CONST UINT64 Ops[14] = {
    TimerOpEl, TimerOpMpidr, TimerOpDaif, TimerOpVbar, TimerOpFreq, TimerOpCount,
    TimerOpCtl, TimerOpCval, TimerOpSre, TimerOpCtlr, TimerOpPmr, TimerOpBpr,
    TimerOpIgrpen, TimerOpRpr
  };
  STATIC CONST UINT64 Address[13] = {
    GD+0xFFE8, GD+4, GD, GR, GR+8, GR, GR+0x14,
    EN, PEND, ACTIVE, CFG, PRIORITY, GD+8
  };
  UINTN I;
  Zero (S, sizeof (*S));
  for (I = 0; I < 14; I++) {
    if (!Read (Ops[I], 0, &S->Value[I])) { return FALSE; }
    S->Value[S7pIrqSnapValid] |= 1ULL << I;
  }
  for (I = 0; I < 13; I++) {
    UINTN Index = I + 14;
    if (Index == S7pIrqSnapBsp) { S->Value[Index] = GR; }
    else if (!Read (Index == S7pIrqSnapRdTyper ? TimerOpLoad64 :
                    Index == S7pIrqSnapPriority ? TimerOpLoad8 : TimerOpLoad32,
                    Address[I], &S->Value[Index])) { return FALSE; }
    S->Value[S7pIrqSnapValid] |= 1ULL << Index;
  }
  return TRUE;
}


STATIC BOOLEAN Scan (S7P_IRQ_SCAN *S, BOOLEAN OwnEnabled, BOOLEAN OwnActive)
{
  UINT64 T, V, Base = GR, Step;
  UINTN I, J, Words;
  Zero (S, sizeof (*S));
  if (!Load (GD+4, &T) || (T & (1ULL << 8)) != 0) { Fail (S7pTimerAdmission); return FALSE; }
  Words = (UINTN)(T & 31) + 1;
  // INTIDs 1020..1023 are special, not implemented distributor sources.
  if (Words > S7P_IRQ_MAX_SPI_WORDS) { Fail (S7pTimerAdmission); return FALSE; }
  S->SpiWords = (UINT32)Words;
  for (I = 1; I < Words; I++) {
    if (!Load (GD+0x100+4*I, &V)) { return FALSE; }
    S->SpiEnable[I] = (UINT32)V;
    if (V != 0 || !Load(GD+0x300+4*I,&V) || V!=0) { Fail (S7pTimerAdmission); return FALSE; }
  }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    S7P_IRQ_RD *R = &S->Rd[I];
    if (Base > GR_END-0x20000) { Fail (S7pTimerAdmission); return FALSE; }
    R->Base = Base;
    if (!Read (TimerOpLoad64, Base+8, &R->Typer) ||
        !Load (Base, &R->Control) || !Load (Base+0x10100, &R->Enable)) { return FALSE; }
    S->FrameCount = (UINT32)I + 1;
    Step = (R->Typer & 2) ? 0x40000 : 0x20000;
    if (Step > GR_END-Base || (I == 0 && (R->Typer >> 32) != 0)) { Fail (S7pTimerAdmission); return FALSE; }
    for (J = 0; J < I; J++) {
      if ((S->Rd[J].Typer >> 32) == (R->Typer >> 32)) { Fail (S7pTimerAdmission); return FALSE; }
    }
    if ((R->Control & 1) != 0) { Fail (S7pTimerAdmission); return FALSE; }
    if ((R->Control & 8) != 0) { Fail (S7pTimerAdmission); return FALSE; }
    if (R->Enable != ((I == 0 && OwnEnabled) ? S7P_IRQ_BIT : 0)) { Fail (S7pTimerAdmission); return FALSE; }
    if(!Load(Base+0x10300,&V) || V!=((I==0 && OwnActive)?PPI:0)) {Fail(S7pTimerAdmission);return FALSE;}
    if ((R->Typer & 16) != 0) { return TRUE; }
    Base += Step;
  }
  Fail (S7pTimerAdmission); return FALSE;
}

STATIC BOOLEAN SameScan (CONST S7P_IRQ_SCAN *A, CONST S7P_IRQ_SCAN *B)
{
  UINTN I;
  if (A->SpiWords != B->SpiWords || A->FrameCount != B->FrameCount) { return FALSE; }
  for (I = 0; I < S7P_IRQ_MAX_SPI_WORDS; I++) {
    if (A->SpiEnable[I] != B->SpiEnable[I]) { return FALSE; }
  }
  for (I = 0; I < S7P_IRQ_MAX_FRAMES; I++) {
    if (A->Rd[I].Base != B->Rd[I].Base || A->Rd[I].Typer != B->Rd[I].Typer ||
        A->Rd[I].Control != B->Rd[I].Control) { return FALSE; }
  }
  return TRUE;
}


STATIC BOOLEAN Gate(BOOLEAN Enabled,BOOLEAN Active,UINT64 SourceCtl,
                   S7P_IRQ_SNAPSHOT *Out,S7P_IRQ_SCAN *ScanOut){
 S7P_IRQ_SNAPSHOT S,C;S7P_IRQ_SCAN Q;UINTN I;UINT64 *V;
 if(!Snapshot(&S))return FALSE;
 V=S.Value;
 if((V[S7pIrqSnapDaif]&~0x80ULL)!=0x340 || (V[S7pIrqSnapTimerCtl]&3)!=SourceCtl ||
    V[S7pIrqSnapGicdCtlr]!=(Enabled?0x12:0x10) || V[S7pIrqSnapIgrpen]!=(Enabled?1:0) ||
    V[S7pIrqSnapEnable]!=(Enabled?PPI:0) || V[S7pIrqSnapActive]!=(Active?PPI:0) ||
    V[S7pIrqSnapRpr]!=(Active?mT->Initial.Value[S7pIrqSnapPriority]:0xFF) ||
    (SourceCtl==2 && (V[S7pIrqSnapPending]&PPI)!=0)) {Fail(S7pTimerAdmission);return FALSE;}
 C=S;C.Value[S7pIrqSnapDaif]=0x3C0;C.Value[S7pIrqSnapTimerCtl]&=~1ULL;
 C.Value[S7pIrqSnapGicdCtlr]=0x10;C.Value[S7pIrqSnapIgrpen]=0;
 C.Value[S7pIrqSnapEnable]=0;C.Value[S7pIrqSnapActive]=0;
 C.Value[S7pIrqSnapPending]&=~PPI;C.Value[S7pIrqSnapRpr]=0xFF;
 if(!S7pIrqAdmitSnapshot(&C)) {Fail(S7pTimerAdmission);return FALSE;}
 if((mT->Flags&S7P_TF_INITIAL_QUIET)!=0){
  for(I=0;I<S7pIrqSnapValid;I++){
   if(I==S7pIrqSnapCounter || I==S7pIrqSnapTimerCtl || I==S7pIrqSnapCval ||
      I==S7pIrqSnapDaif || I==S7pIrqSnapGicdCtlr || I==S7pIrqSnapIgrpen ||
      I==S7pIrqSnapEnable || I==S7pIrqSnapPending || I==S7pIrqSnapActive || I==S7pIrqSnapRpr)continue;
   if(V[I]!=mT->Initial.Value[I]) {Fail(S7pTimerAdmission);return FALSE;}
  }
  if(V[S7pIrqSnapCval]!=mCompare) {Fail(S7pTimerAdmission);return FALSE;}
 }
 if(!Scan(&Q,Enabled,Active) || ((mT->Flags&S7P_TF_INITIAL_QUIET)!=0 && !SameScan(&Q,&mT->ScanInitial)))return FALSE;
 if(Enabled || Active)mT->RunningQuietChecks++;
 if(Out!=NULL)*Out=S;
 if(ScanOut!=NULL)*ScanOut=Q;
 return TRUE;
}
STATIC BOOLEAN Gates(BOOLEAN On){
 if(On){if(!Ppi(TRUE)||!Poll(GR,8,0)||!CpuGroup(TRUE)||!Dist(TRUE))return FALSE;}
 else {if(!Ppi(FALSE)||!Poll(GR,8,0)||!CpuGroup(FALSE)||!Dist(FALSE))return FALSE;}
 mGates=On;return TRUE;
}
STATIC BOOLEAN StopHardware(BOOLEAN Active){
 if(!Ctl(2) || !Poll(SGI+0x200,PPI,0))return FALSE;
 mT->SourceStoppedVerified=1;
 if(!Gates(FALSE) || !Cval(mT->InitialCval))return FALSE;
 mCompare=mT->InitialCval;mT->CurrentCompare=mCompare;
 mT->CvalRestoredVerified=1;
 if(!Gate(FALSE,Active,2,&mT->Final,&mT->ScanFinal))return FALSE;
 mT->GatesRestoredVerified=1;
 mT->FinalCtl=mT->Final.Value[S7pIrqSnapTimerCtl];mT->FinalCval=mT->Final.Value[S7pIrqSnapCval];
 mT->FinalPending=mT->Final.Value[S7pIrqSnapPending];mT->FinalActive=mT->Final.Value[S7pIrqSnapActive];
 mT->FinalGicdCtlr=mT->Final.Value[S7pIrqSnapGicdCtlr];
 mT->FinalIgrpen=mT->Final.Value[S7pIrqSnapIgrpen];mT->FinalEnable=mT->Final.Value[S7pIrqSnapEnable];
 if(!Active)mT->Flags|=S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET;
 return TRUE;
}
BOOLEAN EFIAPI S7pTimerOwnedIrqMayEnable(VOID){
 if(mT==NULL)return FALSE;
 mT->PermitChecks++;
 return mInIrq && mOwned && mPermit && mT->OwnedActive==1 &&
  Gate(mGates,TRUE,2,NULL,NULL);
}
VOID EFIAPI S7pTimerOwnedIrqEnabled(VOID){mT->PermitEnables++;}
BOOLEAN EFIAPI S7pTimerAsyncTailSafe(VOID){
 return mT!=NULL && !mInIrq && !mOwned && !mPermit && mT->FirstFailure==0 &&
  mT->IarReads==mT->EoiWrites && mT->DirWrites==0 &&
  (S7pCpuRead(CpuRegDaif)&0x80)!=0;
}
STATIC VOID Fatal(UINT64 Code){
 Fail(Code);mT->Flags|=S7P_TF_FAILED;mT->State=S7pTimerTerminal;
 S7pCpuMaskIrq(TRUE);mT->FinalDaif=S7pCpuRead(CpuRegDaif);
 mT->Flags|=S7P_TF_TERMINAL_MASKED;mPermit=FALSE;mT->PermitActive=0;
 S7pCpuOwnedIrqPermit(FALSE);
 // One bounded cleanup attempt. A second fault while inside the precise guard
 // is rejected by its single-use descriptor and resident nesting policy.
 if(S7pTimerAccessState.Active==0)StopHardware(mOwned);
 if(mSink!=NULL)mSink(mT);
 S7pCpuWaitForever();
}
STATIC BOOLEAN Live(VOID){return mT!=NULL && mT->State>=S7pTimerReady && mT->State<=S7pTimerStopped;}
STATIC BOOLEAN ThisOk(EFI_TIMER_ARCH_PROTOCOL *This){return This==&mTimer && Live();}
STATIC BOOLEAN RestoreCall(UINT64 OldCompare,BOOLEAN OldGates,UINT64 OldCtl){
 mT->RollbackAttempts++;
 if(!Ctl(2) || !Poll(SGI+0x200,PPI,0) || !Cval(OldCompare) || !Gates(OldGates))return FALSE;
 mCompare=OldCompare;mT->CurrentCompare=OldCompare;
 if(!Ctl(OldCtl) || !Gate(OldGates,mOwned,OldCtl,NULL,NULL))return FALSE;
 mT->RollbackVerified++;return TRUE;
}
STATIC EFI_STATUS EFIAPI Register(EFI_TIMER_ARCH_PROTOCOL *This,EFI_TIMER_NOTIFY Notify){
 EFI_TPL Old;EFI_STATUS Status;
 if(!ThisOk(This))return EFI_INVALID_PARAMETER;
 mT->RegisterCalls++;Old=mBs->RaiseTPL(TPL_HIGH_LEVEL);
 if(Notify!=NULL && mNotify!=NULL)Status=EFI_ALREADY_STARTED;
 else if(Notify==NULL && mNotify==NULL)Status=EFI_INVALID_PARAMETER;
 else {
  mNotify=Notify;mT->NotifyPointer=(UINTN)Notify;
  if(Notify!=NULL){mT->RegisterSuccess++;mT->Flags|=S7P_TF_CORE_REGISTERED;}
  else {mT->UnregisterCalls++;mT->Flags&=~S7P_TF_CORE_REGISTERED;}
  Status=EFI_SUCCESS;
 }
 mBs->RestoreTPL(Old);return Status;
}
STATIC EFI_STATUS EFIAPI Set(EFI_TIMER_ARCH_PROTOCOL *This,UINT64 Request){
 UINT64 Ticks=0,Reported=0,Now=0,Next=0,OldCompare,OldCtl,OldLow;
 BOOLEAN OldGates,Ok,StartEpoch;EFI_TPL OldTpl;
 if(!ThisOk(This))return EFI_INVALID_PARAMETER;
 mT->SetCalls++;
 if(Request!=0 && !S7pTimerQuantize(Request,mT->Frequency,&Ticks,&Reported)){
  mT->ArithmeticRejects++;return EFI_UNSUPPORTED;
 }
 OldTpl=mBs->RaiseTPL(TPL_HIGH_LEVEL);
 if(mBusy){mBs->RestoreTPL(OldTpl);return EFI_DEVICE_ERROR;}
 mBusy=TRUE;
 if(Request!=0 && !Count(&Now)){
  mBusy=FALSE;mBs->RestoreTPL(OldTpl);return EFI_DEVICE_ERROR;
 }
 if(Request!=0 && !Add(Now,Ticks,&Next)){
  mBusy=FALSE;mT->ArithmeticRejects++;mBs->RestoreTPL(OldTpl);return EFI_UNSUPPORTED;
 }
 // No mutation before representability is known. Counter access failures are
 // not arithmetic rejection and must not be reported as harmless overflow.
 if(!Read(TimerOpCtl,0,&OldCtl) || !Gate(mGates,mOwned,mInIrq?2:(mPeriod?1:2),NULL,NULL)){
  // A live admission failure is not proof that enabling I is still safe.
  Fatal(S7pTimerAdmission);return EFI_DEVICE_ERROR;
 }
 OldCompare=mCompare;OldGates=mGates;OldLow=OldCtl&3;StartEpoch=mPeriod==0;
 if(mGeneration==MAX_UINT64){Fatal(S7pTimerArithmetic);return EFI_DEVICE_ERROR;}
 if(Request==0){
  mT->StopCalls++;Ok=StopHardware(mOwned);
 } else {
  Ok=Ctl(2) && Poll(SGI+0x200,PPI,0) && Cval(Next);
  if(Ok){mCompare=Next;mT->CurrentCompare=Next;Ok=Gates(TRUE) && Gate(TRUE,mOwned,2,NULL,NULL);}
  if(Ok && !mInIrq){
   Ok=Count(&Now) && Add(Now,Ticks,&Next) && Cval(Next);
   if(Ok){mCompare=Next;mT->CurrentCompare=Next;Ok=Ctl(1) && Gate(TRUE,FALSE,1,NULL,NULL);}
  }
 }
 if(!Ok){
  // Only a verified original writable configuration permits DEVICE_ERROR return.
  // Counter/pending time itself is not restored; the next real IRQ accounts for it.
  if(!RestoreCall(OldCompare,OldGates,OldLow)){Fatal(S7pTimerRestore);return EFI_DEVICE_ERROR;}
  mBusy=FALSE;mBs->RestoreTPL(OldTpl);return EFI_DEVICE_ERROR;
 }
 mGeneration++;mT->Generation=mGeneration;mT->PeriodChanges++;
 mPeriod=Reported;mTicks=Ticks;mT->RequestedPeriod=Request;mT->EffectivePeriod=Reported;mT->PeriodTicks=Ticks;
 if(Request==0){
  mT->StopSuccess++;mT->DeferredArm=0;mT->DeferredStop=mInIrq?1:0;
  mT->State=mT->PublishObserved?S7pTimerStopped:S7pTimerReady;
 } else {
  if(StartEpoch){mLastNotify=Now;mCarry=0;mEverArmed=TRUE;
   mT->EpochCounter=Now;mT->EpochElapsedBase=mT->ElapsedTotal100ns;mT->EpochRemainderBase=0;}
  mT->LastNotifyCounter=mLastNotify;mT->NotifyRemainder=mCarry;
  mT->Flags|=S7P_TF_EVER_ARMED;
  mT->Flags&=~(S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET);
  mT->GatesRestoredVerified=0;mT->CvalRestoredVerified=0;
  mT->SourceStoppedVerified=mInIrq?1:0;
  mT->DeferredArm=mInIrq?1:0;mT->DeferredStop=0;mT->State=S7pTimerRunning;
 }
 if(mInIrq)mT->CallbackGenerationChanges++;
 mBusy=FALSE;mBs->RestoreTPL(OldTpl);return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Get(EFI_TIMER_ARCH_PROTOCOL *This,UINT64 *Period){
 if(!ThisOk(This) || Period==NULL)return EFI_INVALID_PARAMETER;
 mT->GetCalls++;*Period=mPeriod;return EFI_SUCCESS;
}
STATIC EFI_STATUS EFIAPI Soft(EFI_TIMER_ARCH_PROTOCOL *This){
 if(!ThisOk(This))return EFI_INVALID_PARAMETER;
 mT->SoftCalls++;return EFI_UNSUPPORTED;
}
STATIC EFI_TIMER_ARCH_PROTOCOL mTimer={Register,Set,Get,Soft};
STATIC VOID EFIAPI Interrupt(EFI_EXCEPTION_TYPE Type,EFI_SYSTEM_CONTEXT Context){
 UINT64 Now,CtlValue,Active,Rpr,Iar=0,DT,Duration,Remainder,Next,Gen,OriginalIar;
 EFI_TPL OldTpl;S7P_TIMER_IRQ_LOG *L;UINTN Slot;
 (VOID)Context;
 if(mT==NULL){S7pCpuMaskIrq(TRUE);S7pCpuWaitForever();return;}
 mT->IrqEntries++;
 if(Type!=EXCEPT_AARCH64_IRQ || mInIrq || mT->IrqEntries>S7P_TIMER_TICK_LIMIT){
  Fatal(mT->IrqEntries>S7P_TIMER_TICK_LIMIT?S7pTimerTickBound:S7pTimerNested);return;
 }
 mInIrq=TRUE;mT->InIrq=1;mT->DepthObserved=S7pCpuExceptionDepth();
 mT->EntryDaif=S7pCpuRead(CpuRegDaif);
 if(mT->DepthObserved!=1 || (mT->EntryDaif&0x80)==0 || mPeriod==0 || !mGates || !Count(&Now)){
  Fatal(S7pTimerBadState);return;
 }
 Slot=(UINTN)((mT->IrqEntries-1)%S7P_TIMER_LOG_COUNT);L=&mT->IrqLog[Slot];Zero(L,sizeof(*L));
 L->Sequence=mT->IrqEntries;L->CounterEntry=Now;
 mT->LogEntries++;mT->LogNext=mT->IrqEntries%S7P_TIMER_LOG_COUNT;
 mT->LogWraps=(mT->IrqEntries-1)/S7P_TIMER_LOG_COUNT;
 mT->IarReads++;
 if(!Read(TimerOpIar,0,&Iar)){Fatal(S7pTimerAccessFault);return;}
 Barrier();L->IarRaw=Iar;mT->LastIar=Iar;OriginalIar=Iar;
 if((Iar&0xFFFFFF)>=1020 && (Iar&0xFFFFFF)<=1023){mT->SpuriousCount++;Fatal(S7pTimerSpuriousIrq);return;}
 if(Iar!=27){mT->UnexpectedCount++;Fatal(S7pTimerUnknownIrq);return;}
 mOwned=TRUE;mT->OwnedActive=1;mT->OwnedCount++;L->Flags|=S7P_TL_ACK;
 if(!Load(SGI+0x300,&Active) || !Read(TimerOpRpr,0,&Rpr) || !Read(TimerOpCtl,0,&CtlValue) ||
    Active!=PPI || Rpr!=mT->Initial.Value[S7pIrqSnapPriority] || (CtlValue&7)!=5 ||
    !Delta(Now,mCompare,&DT)){Fatal(S7pTimerAdmission);return;}
 mT->LastRpr=Rpr;
 if(!Ctl(2) || !Poll(SGI+0x200,PPI,0) || !Gate(TRUE,TRUE,2,NULL,NULL)){
  Fatal(S7pTimerReadback);return;
 }
 mT->SourceStoppedVerified=1;L->Flags|=S7P_TL_SOURCE_STOPPED;
 mPermit=TRUE;mT->PermitActive=1;
 if(!S7pCpuOwnedIrqPermit(TRUE)){Fatal(S7pTimerPermit);return;}
 Gen=mGeneration;OldTpl=mBs->RaiseTPL(TPL_HIGH_LEVEL);mT->LastRestoreTpl=OldTpl;
 if(OldTpl>=TPL_HIGH_LEVEL){Fatal(S7pTimerNotifyTpl);return;}
 mT->NotifyDaif=S7pCpuRead(CpuRegDaif);
 if((mT->NotifyDaif&0x80)==0 || !Count(&Now) || !Delta(L->CounterEntry,mLastNotify,&DT) ||
    !S7pTimerElapsed100ns(DT,mT->Frequency,mCarry,&Duration,&Remainder) ||
    !Add(mT->ElapsedTotal100ns,Duration,&mT->ElapsedTotal100ns)){
  Fatal(S7pTimerCounter);return;
 }
 mLastNotify=L->CounterEntry;mCarry=Remainder;
 mT->LastNotifyCounter=L->CounterEntry;mT->LastNotifyDuration=Duration;mT->NotifyRemainder=Remainder;
 L->Duration100ns=Duration;L->Flags|=S7P_TL_NOTIFY_HIGH;mT->LastNotifyTpl=TPL_HIGH_LEVEL;
 if(mNotify!=NULL){mT->NotifyCalls++;mNotify(Duration);}
 L->Flags|=S7P_TL_NOTIFY_RETURNED;
 mBs->RestoreTPL(OldTpl);
 mT->AfterRestoreDaif=S7pCpuRead(CpuRegDaif);
 // Do not call any BootService after this point. Core may have enabled I and
 // dispatched callbacks, but the owned PPI has not been priority-dropped.
 S7pCpuMaskIrq(TRUE);Barrier();
 if(!Count(&Now)){Fatal(S7pTimerCounter);return;}
 L->CounterAfterCallbacks=Now;L->Flags|=S7P_TL_RESTORE_RETURNED;
 if(mT->PermitEnables!=0)L->Flags|=S7P_TL_PERMIT_USED;
 if(mPeriod!=0){
  if(!Gate(TRUE,TRUE,2,NULL,NULL) || !Count(&Now) || !Add(Now,mTicks,&Next) || !Cval(Next)){
   Fatal(S7pTimerArithmetic);return;
  }
  mCompare=Next;mT->CurrentCompare=Next;
  if(!Ctl(1)){Fatal(S7pTimerReadback);return;}
  mT->SourceStoppedVerified=0;L->Flags|=S7P_TL_REARMED;
 } else if(!Gate(FALSE,TRUE,2,NULL,NULL)){Fatal(S7pTimerReadback);return;}
 mT->DeferredArm=0;
 if(Gen!=mGeneration)L->Generation=mGeneration;else L->Generation=Gen;
 L->Compare=mCompare;
 mPermit=FALSE;mT->PermitActive=0;
 if(!S7pCpuOwnedIrqPermit(FALSE)){Fatal(S7pTimerPermit);return;}
 mT->EoiDaif=S7pCpuRead(CpuRegDaif);
 if((mT->EoiDaif&0x80)==0 || !Read(TimerOpCval,0,&Next) || Next!=mCompare ||
    !Count(&mT->LastBeforeEoiCounter)){Fatal(S7pTimerPermit);return;}
 if(mPeriod!=0){
  if(!Delta(mCompare,mT->LastBeforeEoiCounter,&DT) || DT==0){Fatal(S7pTimerCounter);return;}
  L->Flags|=S7P_TL_FUTURE_VERIFIED;
 }
 Iar=OriginalIar;mT->EoiWrites++;
 if(!S7pTimerAccess(TimerOpEoi,0,&Iar)){Fatal(S7pTimerAccessFault);return;}
 Barrier();
 if(!Load(SGI+0x300,&Active) || !Read(TimerOpRpr,0,&Rpr) || Active!=0 || Rpr!=0xFF ||
    !Count(&mT->LastEoiCounter)){Fatal(S7pTimerReadback);return;}
 L->Flags|=S7P_TL_EOI|S7P_TL_ACTIVE_CLEARED;
 mOwned=FALSE;mT->OwnedActive=0;mInIrq=FALSE;mT->InIrq=0;
 if(mPeriod==0){
  mT->DeferredStop=0;
  if(!Gate(FALSE,FALSE,2,&mT->Final,&mT->ScanFinal)){Fatal(S7pTimerRestore);return;}
  mT->Flags|=S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET;mT->FinalActive=0;
 }
}
EFI_STATUS EFIAPI S7pTimerInstallResident(S7P_TIMER_RECORD *Record,EFI_CPU_ARCH_PROTOCOL *Cpu,
 EFI_BOOT_SERVICES *BootServices,S7P_TIMER_FATAL_SINK Sink){
 EFI_TPL Old;UINT64 V,OldFault,Start,Now,DT;UINTN I;EFI_STATUS Status;
#ifdef S7P_TIMER_HOST_TEST
 if(Record==NULL || mT!=NULL || Cpu==NULL || BootServices==NULL)return EFI_INVALID_PARAMETER;
#else
 if((UINTN)Record!=S7P_TIMER_ADDRESS || mT!=NULL || Cpu==NULL || BootServices==NULL)return EFI_INVALID_PARAMETER;
#endif
 mT=Record;mCpu=Cpu;mBs=BootServices;mSink=Sink;Zero(mT,sizeof(*mT));
 mT->Magic=S7P_TIMER_MAGIC;mT->Version=S7P_TIMER_VERSION;mT->Size=sizeof(*mT);
 mT->PollLimit=S7P_IRQ_POLL_LIMIT;mT->StallLimit=S7P_IRQ_STAGNANT_LIMIT;mT->TickLimit=S7P_TIMER_TICK_LIMIT;
 Old=mBs->RaiseTPL(TPL_HIGH_LEVEL);
 Status=S7pCpuSetSyncFaultFilter(S7pTimerRecoverFault);
 if(EFI_ERROR(Status)){Fail(S7pTimerBadState);mBs->RestoreTPL(Old);return Status;}
 mSelfTesting=TRUE;V=0;OldFault=mT->AccessFaults;
 if(S7pTimerAccess(TimerOpBrk,0,&V) || mT->AccessFaults!=OldFault+1 || mT->FaultEsr!=0xF2007362ULL){
  mSelfTesting=FALSE;Fail(S7pTimerAccessFault);mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;
 }
 mT->GuardBrkPassed=1;OldFault=mT->AccessFaults;
 if(S7pTimerAccess(TimerOpUnmapped,0x40000000ULL,&V) || mT->AccessFaults!=OldFault+1 ||
    mT->FaultFar!=0x40000000ULL || (mT->FaultEsr&63)<4 || (mT->FaultEsr&63)>7){
  mSelfTesting=FALSE;Fail(S7pTimerAccessFault);mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;
 }
 mSelfTesting=FALSE;mT->GuardAbortPassed=1;mT->GuardSelfTests=2;
 if(!Read(TimerOpFreq,0,&mT->Frequency) || mT->Frequency==0 || mT->Frequency>1000000000ULL){
  Fail(S7pTimerCounter);mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;
 }
 mT->BudgetTicks=(mT->Frequency+49)/50;
 if(!Count(&Start)){mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;}
 for(I=0;I<S7P_IRQ_STAGNANT_LIMIT;I++){
  if(!Count(&Now) || !Delta(Now,Start,&DT)){Fail(S7pTimerCounter);mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;}
  if(DT!=0)break;
 }
 if(I==S7P_IRQ_STAGNANT_LIMIT || !Gate(FALSE,FALSE,2,&mT->Initial,&mT->ScanInitial)){
  Fail(S7pTimerAdmission);mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;
 }
 mT->InitialCtl=mT->Initial.Value[S7pIrqSnapTimerCtl];
 mT->InitialCval=mT->Initial.Value[S7pIrqSnapCval];mCompare=mT->InitialCval;
 mT->CurrentCompare=mCompare;mT->Flags|=S7P_TF_INITIAL_QUIET;mT->InitialQuietChecks=1;
 if(!Gate(FALSE,FALSE,2,NULL,NULL)){mBs->RestoreTPL(Old);return EFI_DEVICE_ERROR;}
 mT->InitialQuietChecks++;
 Status=mCpu->RegisterInterruptHandler(mCpu,EXCEPT_AARCH64_IRQ,Interrupt);
 if(EFI_ERROR(Status)){Fail(S7pTimerBadState);mBs->RestoreTPL(Old);return Status;}
 mT->Flags|=S7P_TF_IRQ_HANDLER;mT->State=S7pTimerReady;
 mT->SourceStoppedVerified=1;mT->GatesRestoredVerified=1;mT->CvalRestoredVerified=1;
 mT->Final=mT->Initial;mT->ScanFinal=mT->ScanInitial;
 mT->FinalCtl=mT->InitialCtl;mT->FinalCval=mT->InitialCval;
 mT->FinalPending=mT->Final.Value[S7pIrqSnapPending];mT->FinalActive=0;
 mT->FinalGicdCtlr=0x10;mT->FinalIgrpen=0;mT->FinalEnable=0;
 mT->Flags|=S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET;
 mBs->RestoreTPL(Old);return EFI_SUCCESS;
}
EFI_TIMER_ARCH_PROTOCOL *EFIAPI S7pTimerGetProtocol(VOID){return Live()?&mTimer:NULL;}
EFI_STATUS EFIAPI S7pTimerBeginPublication(VOID){
 EFI_TPL Old;BOOLEAN Ok;
 if(mT==NULL || mT->State!=S7pTimerReady || mT->PublishArmed!=0 || mPeriod!=0 || mNotify!=NULL)
  return EFI_NOT_READY;
 Old=mBs->RaiseTPL(TPL_HIGH_LEVEL);Ok=Gate(FALSE,FALSE,2,NULL,NULL);
 if(Ok){mT->PublishArmed=1;mT->Flags|=S7P_TF_PUBLICATION_SEALED;mT->State=S7pTimerPublicationArmed;}
 mBs->RestoreTPL(Old);return Ok?EFI_SUCCESS:EFI_DEVICE_ERROR;
}
EFI_STATUS EFIAPI S7pTimerObservePublication(VOID){
 if(mT==NULL || mT->State!=S7pTimerPublicationArmed || mNotify==NULL || mT->RegisterSuccess!=1)
  return EFI_NOT_READY;
 mT->PublishObserved=1;mT->Flags|=S7P_TF_PUBLICATION_OBSERVED;mT->State=S7pTimerPublished;
 return EFI_SUCCESS;
}
BOOLEAN EFIAPI S7pTimerCheckStopped(VOID){
 EFI_TPL Old;BOOLEAN Ok;
 if(mT==NULL || mPeriod!=0 || mInIrq || mOwned || mPermit)return FALSE;
 if(mT->State==S7pTimerTerminal){
  if((S7pCpuRead(CpuRegDaif)&0x80)==0)return FALSE;
  Ok=Gate(FALSE,FALSE,2,&mT->Final,&mT->ScanFinal) && mCompare==mT->InitialCval;
  if(Ok){mT->FinalQuietChecks++;mT->Flags|=S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET;}
  return Ok;
 }
 if(!Live())return FALSE;
 Old=mBs->RaiseTPL(TPL_HIGH_LEVEL);
 Ok=Gate(FALSE,FALSE,2,&mT->Final,&mT->ScanFinal) && mCompare==mT->InitialCval;
 if(Ok){mT->FinalQuietChecks++;mT->Flags|=S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET;}
 mBs->RestoreTPL(Old);return Ok;
}
BOOLEAN EFIAPI S7pTimerTerminalStop(UINT64 Code){
 BOOLEAN Ok;
 if(mT==NULL)return FALSE;
 S7pCpuMaskIrq(TRUE);mT->FinalDaif=S7pCpuRead(CpuRegDaif);
 mT->Flags&=~(S7P_TF_STOP_VERIFIED|S7P_TF_FINAL_QUIET|S7P_TF_TERMINAL_MASKED);
 if((mT->FinalDaif&0x80)!=0)mT->Flags|=S7P_TF_TERMINAL_MASKED;
 mPermit=FALSE;mT->PermitActive=0;S7pCpuOwnedIrqPermit(FALSE);
 // Before complete admission there is no owned CVAL/controller image. Stop
 // only the known inherited source; never invent a zero baseline or close a
 // foreign source's controller state while claiming successful restoration.
 if((mT->Flags&S7P_TF_INITIAL_QUIET)==0){
  mT->SourceStoppedVerified=Ctl(2)?1:0;
  if(Code!=0){Fail(Code);mT->Flags|=S7P_TF_FAILED;}
  mT->State=S7pTimerTerminal;return FALSE;
 }
 Ok=StopHardware(mOwned);
 if(Ok && !mOwned){mPeriod=0;mTicks=0;mT->EffectivePeriod=0;mT->PeriodTicks=0;}
 if(Code!=0){Fail(Code);mT->Flags|=S7P_TF_FAILED;}
 mT->State=S7pTimerTerminal;
 return Ok && !mOwned && (mT->FinalDaif&0x80)!=0;
}
