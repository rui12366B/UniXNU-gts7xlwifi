/* Scalar predicates used by the actual SEC publisher and host counterexamples. */
#ifndef S7P_LOW_FD_MMU_POLICY_H
#define S7P_LOW_FD_MMU_POLICY_H
#define S7P_LOW_FD_BASE 0xce000000ULL
#define S7P_LOW_FD_SIZE 0x00700000ULL
#define S7P_LOW_FD_SLOT 0x200ULL
#define S7P_LOW_FD_BODY 0x154ULL
#define S7P_LOW_FD_POOL 0xc0000000ULL
#define S7P_LOW_FD_POOL_TOP 0xcdfc0000ULL
#define S7P_LOW_FD_MAX_HOBS 256U
#define S7P_LOW_FD_MAX_HOB_BYTES 0x100000ULL
static int S7pLowFdLayoutValid(unsigned long long base,unsigned long long size,
                               unsigned long long helper,unsigned long long body) {
 return base==S7P_LOW_FD_BASE && size==S7P_LOW_FD_SIZE &&
  body==S7P_LOW_FD_BODY && !(helper&(S7P_LOW_FD_SLOT-1)) &&
  helper>=base && helper-base<=size-S7P_LOW_FD_SLOT &&
  (helper>>12)==((helper+S7P_LOW_FD_SLOT-1)>>12);
}
static int S7pLowFdHobBoundsValid(unsigned long long begin,unsigned long long memoryBottom,
 unsigned long long memoryTop,unsigned long long freeBottom,unsigned long long freeTop,
 unsigned long long end,unsigned long long need) {
 return begin==S7P_LOW_FD_POOL && memoryBottom==S7P_LOW_FD_POOL &&
  memoryTop==S7P_LOW_FD_POOL_TOP && !(end&7) && end>=begin &&
  end-begin<=S7P_LOW_FD_MAX_HOB_BYTES && end<=memoryTop-8 &&
  freeBottom==end+8 && freeBottom<=freeTop && freeTop<=memoryTop &&
  need<=freeTop-freeBottom;
}
static int S7pLowFdHobSpanValid(unsigned long long at,unsigned long long end,
                               unsigned int length) {
 return at<=end && length>=8 && !(length&7) && length<=end-at;
}
#endif
