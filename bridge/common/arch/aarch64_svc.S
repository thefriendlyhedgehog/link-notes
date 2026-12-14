// AArch64 SVC wrappers, TLS accessor, and instruction cache invalidation.
.section .text, "ax"

.global svc_query_memory
.hidden svc_query_memory
svc_query_memory:               // (MemoryInfo *, u32 *page, u64 address)
    str     x1, [sp, #-16]!
    mov     x1, x2
    svc     #0x06
    ldr     x2, [sp], #16
    str     w1, [x2]
    ret

.global svc_send_sync_request
.hidden svc_send_sync_request
svc_send_sync_request:
    svc     #0x21
    ret

.global svc_close_handle
.hidden svc_close_handle
svc_close_handle:
    svc     #0x16
    ret

// (u32 *handle, entry, arg, stack top, priority, core)
.global svc_create_thread
.hidden svc_create_thread
svc_create_thread:
    str     x0, [sp, #-16]!
    svc     #0x08
    ldr     x2, [sp], #16
    str     w1, [x2]
    ret

.global svc_start_thread
.hidden svc_start_thread
svc_start_thread:
    svc     #0x09
    ret

.global svc_sleep_thread
.hidden svc_sleep_thread
svc_sleep_thread:
    svc     #0x0b
    ret

// (u32 *priority, u32 thread)
.global svc_get_thread_priority
.hidden svc_get_thread_priority
svc_get_thread_priority:
    str     x0, [sp, #-16]!
    svc     #0x0c
    ldr     x2, [sp], #16
    str     w1, [x2]
    ret

// (u64 *out, u32 id0, u32 handle, u64 id1)
.global svc_get_info
.hidden svc_get_info
svc_get_info:
    str     x0, [sp, #-16]!
    svc     #0x29
    ldr     x2, [sp], #16
    str     x1, [x2]
    ret

// (u64 *out, u32 resource limit, u32 which)
.global svc_limit_value
.hidden svc_limit_value
svc_limit_value:
    str     x0, [sp, #-16]!
    svc     #0x30
    ldr     x2, [sp], #16
    str     x1, [x2]
    ret

.global svc_current_value
.hidden svc_current_value
svc_current_value:
    str     x0, [sp, #-16]!
    svc     #0x31
    ldr     x2, [sp], #16
    str     x1, [x2]
    ret

.global kh_get_tls
.hidden kh_get_tls
kh_get_tls:
    mrs     x0, tpidrro_el0
    ret

// (uintptr_t addr, size_t size)
.global kh_icache_invalidate
.hidden kh_icache_invalidate
kh_icache_invalidate:
    cbz     x1, 2f
    add     x2, x0, x1
    and     x0, x0, #~63
1:
    ic      ivau, x0
    add     x0, x0, #64
    cmp     x0, x2
    b.lo    1b
2:
    dsb     ish
    isb
    ret
