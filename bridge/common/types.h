#ifndef S1_COMPAT_COMMON_TYPES_H
#define S1_COMPAT_COMMON_TYPES_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long long s64;
typedef __SIZE_TYPE__ size_t;
typedef __UINTPTR_TYPE__ uintptr_t;
typedef u32 Result;

#define NULL ((void *)0)
#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

#define CUR_PROCESS_HANDLE 0xffff8001u
#define PAGE_SIZE 0x1000ULL
#define HIDDEN __attribute__((visibility("hidden")))

typedef struct {
    u64 addr, size;
    u32 type, attr, perm, ipc_ref, dev_ref, pad;
} MemoryInfo;

#endif
