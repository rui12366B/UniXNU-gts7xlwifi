/* Pure numeric assembler/C ABI. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_OWNED_ENTRY_OFFSETS_H
#define S7P_OWNED_ENTRY_OFFSETS_H
#define OE_STATE 24
#define OE_FLAGS 32
#define OE_DIFF 40
#define OE_FAILURE 48
#define OE_ENTRY 56
#define OE_IMAGE 64
#define OE_ST 72
#define OE_STATUS 80
#define OE_RETURNED 88
#define OE_RESTORE_ATTEMPT 96
#define OE_RESTORE_VERIFIED 104
#define OE_PUBLISH_COUNT 112
#define OE_CACHE_LINE 120
#define OE_FRAME_SP 128
#define OE_BOUNDARY 136
#define OE_RAW_DAIF 144
#define OE_EXPECTED_VBAR 152
#define OE_EXPECTED_SP0 160
#define OE_BEFORE 256
#define OE_AFTER 384
#define OE_RESTORED 512
#define OS_DAIF 0
#define OS_VBAR 8
#define OS_SP0 16
#define OS_SP 24
#define OS_SCTLR 32
#define OS_TCR 40
#define OS_TTBR0 48
#define OS_TTBR1 56
#define OS_MAIR 64
#define OS_CPACR 72
#define OS_SPSEL 80
#define OS_EL 88
#define OS_CNTKCTL 96
#define OS_VALID 104
#endif
