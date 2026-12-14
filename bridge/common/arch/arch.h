#ifndef S1_COMPAT_COMMON_ARCH_H
#define S1_COMPAT_COMMON_ARCH_H

#include "../types.h"

/* SVC & architecture helpers (all hidden within the module). */
extern Result svc_query_memory(MemoryInfo *info, u32 *page, u64 addr) HIDDEN;
extern Result svc_send_sync_request(u32 handle) HIDDEN;
extern Result svc_close_handle(u32 handle) HIDDEN;
extern Result svc_create_thread(u32 *out, u64 entry, u64 arg, u64 stack_top, u32 priority, int core) HIDDEN;
extern Result svc_start_thread(u32 thread) HIDDEN;
extern void svc_sleep_thread(s64 ns) HIDDEN;
extern Result svc_get_thread_priority(u32 *out, u32 thread) HIDDEN;
extern Result svc_get_info(u64 *out, u32 id0, u32 handle, u64 id1) HIDDEN;
extern Result svc_limit_value(u64 *out, u32 limit, u32 which) HIDDEN;
extern Result svc_current_value(u64 *out, u32 limit, u32 which) HIDDEN;
extern u8 *kh_get_tls(void) HIDDEN;
extern void kh_icache_invalidate(uintptr_t addr, size_t size) HIDDEN;

/* Imports from game sdk. */
extern void _ZN2nn2sm10InitializeEv(void);
#ifdef __aarch64__
extern Result _ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm(u32 *out, const char *name, u64 len);
#else
extern Result _ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcj(u32 *out, const char *name, u32 len);
#endif
extern void *malloc(size_t size);

static inline Result kh_sm_get_service_handle(u32 *out, const char *name, u32 len) {
#ifdef __aarch64__
    return _ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm(out, name, (u64)len);
#else
    return _ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcj(out, name, len);
#endif
}

#endif
