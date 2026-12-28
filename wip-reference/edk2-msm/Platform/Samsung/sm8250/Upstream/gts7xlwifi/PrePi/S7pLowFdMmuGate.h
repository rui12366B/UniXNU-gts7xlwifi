/* Explicit experimental source gate. Never admitted by default. */
#ifndef S7P_LOW_FD_MMU_GATE_H
#define S7P_LOW_FD_MMU_GATE_H
#ifndef S7P_LOW_FD_MMU_HELPER_ENABLE
#define S7P_LOW_FD_MMU_HELPER_ENABLE 0
#endif
#if S7P_LOW_FD_MMU_HELPER_ENABLE != 0 && S7P_LOW_FD_MMU_HELPER_ENABLE != 1
#error S7P_LOW_FD_MMU_HELPER_ENABLE_must_be_0_or_1
#endif
#endif
