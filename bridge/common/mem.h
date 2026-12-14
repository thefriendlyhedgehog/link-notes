#ifndef S1_COMPAT_COMMON_MEM_H
#define S1_COMPAT_COMMON_MEM_H

#include "types.h"

static inline void kh_memset(void *dst, u8 value, size_t size) {
    volatile u8 *d = (volatile u8 *)dst;
    while (size--) *d++ = value;
}

static inline void kh_memcpy(void *dst, const void *src, size_t size) {
    volatile u8 *d = (volatile u8 *)dst;
    const volatile u8 *s = (const volatile u8 *)src;
    while (size--) *d++ = *s++;
}

static inline int kh_memcmp(const void *a, const void *b, size_t size) {
    const u8 *pa = (const u8 *)a;
    const u8 *pb = (const u8 *)b;
    while (size--) {
        if (*pa != *pb) return (int)*pa - (int)*pb;
        pa++;
        pb++;
    }
    return 0;
}

#endif
