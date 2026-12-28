/* Normal image-entry return only. No Boot Services or MMU writes.
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */
#include "S7pOwnedEntryOffsets.h"
.text
.balign 4

.macro record_base reg
 movz \reg,#0xf000
 movk \reg,#0xcf02,lsl#16
.endm
.macro difference sysreg, saved, bit
 mrs x9,\sysreg
 cmp x9,\saved
 cset x11,ne
 orr x15,x15,x11,lsl#\bit
.endm
.macro capture offset
 mrs x9,daif
 str x9,[x10,#(\offset+OS_DAIF)]
 mrs x9,vbar_el1
 str x9,[x10,#(\offset+OS_VBAR)]
 mrs x9,spsel
 str x9,[x10,#(\offset+OS_SPSEL)]
 mov x11,#0x1fff
 cbz x9,.Lskip_sp0_\@
 mrs x9,sp_el0
 str x9,[x10,#(\offset+OS_SP0)]
 b .Lsp0_done_\@
.Lskip_sp0_\@:
 str xzr,[x10,#(\offset+OS_SP0)]
 mov x11,#0x1ffb
.Lsp0_done_\@:
 str x11,[x10,#(\offset+OS_VALID)]
 mov x9,sp
 str x9,[x10,#(\offset+OS_SP)]
 mrs x9,sctlr_el1
 str x9,[x10,#(\offset+OS_SCTLR)]
 mrs x9,tcr_el1
 str x9,[x10,#(\offset+OS_TCR)]
 mrs x9,ttbr0_el1
 str x9,[x10,#(\offset+OS_TTBR0)]
 mrs x9,ttbr1_el1
 str x9,[x10,#(\offset+OS_TTBR1)]
 mrs x9,mair_el1
 str x9,[x10,#(\offset+OS_MAIR)]
 mrs x9,cpacr_el1
 str x9,[x10,#(\offset+OS_CPACR)]
 mrs x9,currentel
 str x9,[x10,#(\offset+OS_EL)]
 mrs x9,cntkctl_el1
 str x9,[x10,#(\offset+OS_CNTKCTL)]
.endm

.global S7pOwnedEntryCall
.type S7pOwnedEntryCall,%function
S7pOwnedEntryCall:
 /* x0=original EntryPoint, x1=ImageHandle, x2=SystemTable. No frame
    or SP_EL0 access before checking EL/SPSel and the actual current SP. */
 mrs x16,daif
 msr daifset,#15
 isb
 mov x15,#1
 mrs x9,currentel
 cmp x9,#4
 b.ne S7pOwnedEntryTranslationHalt
 mov x15,#2
 mrs x9,spsel
 cmp x9,#1
 b.ne S7pOwnedEntryTranslationHalt
 mov x9,sp
 movz x11,#0
 movk x11,#0xcdfc,lsl#16
 add x11,x11,#96
 cmp x9,x11
 b.lo .Lpre_stack_no_memory
 movz x11,#0
 movk x11,#0xce00,lsl#16
 cmp x9,x11
 b.hi .Lpre_stack_no_memory
 tst x9,#15
 b.ne .Lpre_stack_no_memory
 sub sp,sp,#96
 stp x29,x30,[sp,#0]
 stp x19,x20,[sp,#16]
 stp x21,x22,[sp,#32]
 stp x23,x24,[sp,#48]
 stp x25,x26,[sp,#64]
 stp x27,x28,[sp,#80]
 mov x29,sp
 mov x28,x16
 record_base x10
 /* Independent Core admission precedes this duplicate exact-header gate. */
 ldr x9,[x10]
 movz x11,#0x5354
 movk x11,#0x5037,lsl#16
 movk x11,#0x5245,lsl#32
 movk x11,#0x314e,lsl#48
 cmp x9,x11
 b.ne .Lpre_arm
 ldr x9,[x10,#8]
 cmp x9,#1
 b.ne .Lpre_arm
 ldr x9,[x10,#16]
 cmp x9,#4096
 b.ne .Lpre_arm
 ldr x9,[x10,#OE_STATE]
 cmp x9,#1
 b.ne .Lpre_arm
 ldr x9,[x10,#OE_ENTRY]
 cmp x9,x0
 b.ne .Lpre_arm
 ldr x9,[x10,#OE_IMAGE]
 cmp x9,x1
 b.ne .Lpre_arm
 ldr x9,[x10,#OE_ST]
 cmp x9,x2
 b.ne .Lpre_arm
 ldr x9,[x10,#OE_BOUNDARY]
 cmp x9,#1
 b.ne .Lpre_arm
 /* Seven non-owned controls live in ABI callee-saved GPRs across the call.
    These are compared before touching the record or saved frame on return. */
 mrs x19,sctlr_el1
 mrs x20,tcr_el1
 mrs x21,ttbr0_el1
 mrs x22,ttbr1_el1
 mrs x23,mair_el1
 mrs x24,cpacr_el1
 mrs x25,cntkctl_el1
 mrs x26,sp_el0
 mrs x27,vbar_el1
 capture OE_BEFORE
 str x28,[x10,#(OE_BEFORE+OS_DAIF)]
 str x29,[x10,#OE_FRAME_SP]
 mov x9,#1
 str x9,[x10,#OE_FLAGS]
 /* Core TPL_APPLICATION may enter with IRQ enabled (340) or masked (3C0).
    D/A/F remain masked. Preserve the exact observed IRQ state for the app. */
 orr x9,x28,#0x80
 cmp x9,#0x3c0
 b.ne .Lpre_daif
 ldr x9,[x10,#OE_EXPECTED_VBAR]
 cmp x27,x9
 b.ne .Lpre_vbar
 tst x27,#0x7ff
 b.ne .Lpre_vbar
 movz x11,#0
 movk x11,#0xc000,lsl#16
 cmp x27,x11
 b.lo .Lpre_vbar
 movz x11,#0
 movk x11,#0xcdfc,lsl#16
 cmp x27,x11
 b.hs .Lpre_vbar
 movz x11,#0xe000
 movk x11,#0xcf02,lsl#16
 cmp x26,x11
 b.ne .Lpre_sp0
 ldr x9,[x10,#OE_EXPECTED_SP0]
 cmp x26,x9
 b.ne .Lpre_sp0
 mov x9,#7
 str x9,[x10,#OE_FLAGS]
 mov x9,#2
 str x9,[x10,#OE_STATE]
 bl .Lpublish
 ldr x16,[x10,#OE_ENTRY]
 ldr x0,[x10,#OE_IMAGE]
 ldr x1,[x10,#OE_ST]
 /* The original function is invoked exactly once; no Image->EntryPoint
    pointer is replaced and no fabricated EFI status is returned. */
 msr daif,x28
 isb
 blr x16
.global S7pOwnedEntryReturned
S7pOwnedEntryReturned:
 mov x17,x0
 mrs x16,daif
 msr daifset,#15
 isb
 mov x15,#0
 mrs x9,currentel
 cmp x9,#4
 b.ne .Lpost_el_no_memory
 mrs x9,spsel
 cmp x9,#1
 cset x11,ne
 orr x15,x15,x11,lsl#1
 difference sctlr_el1,x19,3
 difference tcr_el1,x20,4
 difference ttbr0_el1,x21,5
 difference ttbr1_el1,x22,6
 difference mair_el1,x23,7
 mov x9,sp
 cmp x9,x29
 cset x11,ne
 orr x15,x15,x11,lsl#2
 difference cpacr_el1,x24,8
 difference cntkctl_el1,x25,9
 cbnz x15,S7pOwnedEntryTranslationHalt
 /* Matching translation register values are NOT proof unchanged page-table
    bytes. Every non-owned register and actual SP matched before any record
    or saved-frame access. The mapped-page assumption still applies. */
.global S7pOwnedEntryPostRecordAccess
S7pOwnedEntryPostRecordAccess:
 record_base x10
 str x17,[x10,#OE_STATUS]
 str x16,[x10,#OE_RAW_DAIF]
 mov x9,#1
 str x9,[x10,#OE_RETURNED]
 capture OE_AFTER
 str x16,[x10,#(OE_AFTER+OS_DAIF)]
 str x15,[x10,#OE_DIFF]
 ldr x9,[x10,#OE_FLAGS]
 orr x9,x9,#0x18
 str x9,[x10,#OE_FLAGS]
 mov x9,#3
 str x9,[x10,#OE_STATE]
 ldr x9,[x10,#OE_FLAGS]
 orr x9,x9,#0x60
 str x9,[x10,#OE_FLAGS]
 mov x9,#1
 str x9,[x10,#OE_RESTORE_ATTEMPT]
 mov x9,#4
 str x9,[x10,#OE_STATE]
 /* Only the two owned vector/exception-stack registers are written. */
 msr sp_el0,x26
 msr vbar_el1,x27
 isb
 mrs x9,vbar_el1
 cmp x9,x27
 b.ne .Lrestore_failed
 mrs x9,sp_el0
 cmp x9,x26
 b.ne .Lrestore_failed
 msr daif,x28
 isb
 mrs x9,daif
 cmp x9,x28
 b.ne .Lrestore_failed
 capture OE_RESTORED
 mov x9,#1
 str x9,[x10,#OE_RESTORE_VERIFIED]
 mov x9,#0x3ff
 str x9,[x10,#OE_FLAGS]
 mov x9,#5
 str x9,[x10,#OE_STATE]
 bl .Lpublish
 mov x0,x17
.global S7pOwnedEntryStackRestore
S7pOwnedEntryStackRestore:
 ldp x29,x30,[sp,#0]
 ldp x19,x20,[sp,#16]
 ldp x21,x22,[sp,#32]
 ldp x23,x24,[sp,#48]
 ldp x25,x26,[sp,#64]
 ldp x27,x28,[sp,#80]
 add sp,sp,#96
 ret

.Lpre_arm: mov x9,#1; b .Lpre_rejected
.Lpre_daif: mov x9,#4; b .Lpre_rejected
.Lpre_vbar: mov x9,#5; b .Lpre_rejected
.Lpre_sp0: mov x9,#6; b .Lpre_rejected
.Lpre_rejected:
 msr daifset,#15
 isb
 str x9,[x10,#OE_FAILURE]
 mov x9,#0xf0
 str x9,[x10,#OE_STATE]
 bl .Lpublish
 b S7pOwnedEntryRecordedHalt
.Lrestore_failed:
 msr daifset,#15
 isb
 mov x9,#9
 str x9,[x10,#OE_FAILURE]
 mov x9,#0xf2
 str x9,[x10,#OE_STATE]
 bl .Lpublish
 b S7pOwnedEntryRecordedHalt
.Lpre_stack_no_memory:
 mov x15,#4
 b S7pOwnedEntryTranslationHalt
.Lpost_el_no_memory:
 orr x15,x15,#1
.global S7pOwnedEntryTranslationHalt
S7pOwnedEntryTranslationHalt:
 /* No memory/stack access and no translation-control write here. Pending
    pre-call record remains; debugger sees x15=mismatch,x16=DAIF,x17=status. */
 msr daifset,#15
 isb
1: wfe
 b 1b
.global S7pOwnedEntryRecordedHalt
S7pOwnedEntryRecordedHalt:
 msr daifset,#15
 isb
2: wfe
 b 2b
.size S7pOwnedEntryCall,.-S7pOwnedEntryCall

.global S7pOwnedEntryHold
.type S7pOwnedEntryHold,%function
S7pOwnedEntryHold:
 mov x15,x0
 mov x17,x1
 mrs x16,daif
 msr daifset,#15
 isb
.global S7pOwnedEntryExternalHalt
S7pOwnedEntryExternalHalt:
3: wfe
 b 3b
.size S7pOwnedEntryHold,.-S7pOwnedEntryHold

/* Clean only the owned4K checkpoint page. CTR_EL0.DminLine gives4<<field;
   exactly1..1024 real DC CVAC operations, then DSB. No Boot Service call. */
.Lpublish:
 ldr x11,[x10,#OE_PUBLISH_COUNT]
 add x11,x11,#1
 str x11,[x10,#OE_PUBLISH_COUNT]
 ldr x11,[x10,#OE_FLAGS]
 orr x11,x11,#0x200
 str x11,[x10,#OE_FLAGS]
 mrs x11,ctr_el0
 ubfx x11,x11,#16,#4
 mov x12,#4
 lsl x12,x12,x11
 str x12,[x10,#OE_CACHE_LINE]
 mov x11,x10
 add x13,x10,#4096
 dsb sy
4: dc cvac,x11
 add x11,x11,x12
 cmp x11,x13
 b.lo 4b
 dsb sy
 ret
