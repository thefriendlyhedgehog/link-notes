#include "cmif.h"
#include "arch/arch.h"
#include "mem.h"

/* Freestanding memset/memcpy for compiler-emitted struct initialization. */
HIDDEN void *memset(void *dst, int value, size_t size) {
    kh_memset(dst, (u8)value, size);
    return dst;
}

HIDDEN void *memcpy(void *dst, const void *src, size_t size) {
    kh_memcpy(dst, src, size);
    return dst;
}

Result kh_cmif_send(u32 session, u32 command, const KhCmifRequest *r) {
    u32 *tls = (u32 *)kh_get_tls();
    kh_memset(tls, 0, 0x100);

    const u32 buffers = (r->buffers[0].data ? 1u : 0u) + (r->buffers[1].data ? 1u : 0u);
#ifndef KH_CMIF_NO_RECV
    const u32 recv_buffers = r->recv_buffer.data ? 1u : 0u;
#else
    const u32 recv_buffers = 0u;
#endif
    const u32 special = (r->send_pid || r->copy_handle) ? 1u : 0u;
    const u32 raw_words = (0x20u + r->in_size + 3u) / 4u;

    tls[0] = 4u | (r->pointer ? (1u << 16) : 0u) | (buffers << 20) | (recv_buffers << 24);
    tls[1] = (raw_words & 0x3ffu) | (special << 31);

    u32 at = 2;
    if (special) {
        tls[at++] = (r->send_pid ? 1u : 0u) | (r->copy_handle ? 2u : 0u);
        if (r->send_pid) at += 2;
        if (r->copy_handle) tls[at++] = r->copy_handle;
    }
    if (r->pointer) {
        const uintptr_t ptr = (uintptr_t)r->pointer;
        const u32 hi = (sizeof(uintptr_t) > 4)
                           ? (((u32)(((u64)ptr >> 36) & 0x3fu) << 6) |
                              ((u32)(((u64)ptr >> 32) & 0xfu) << 12))
                           : 0u;
        tls[at++] = (r->pointer_size << 16) | hi;
        tls[at++] = (u32)ptr;
    }
    for (u32 i = 0; i < buffers; i++) {
        const uintptr_t ptr = (uintptr_t)r->buffers[i].data;
        const u32 hi = (sizeof(uintptr_t) > 4)
                           ? (((u32)(((u64)ptr >> 36) & 0xfu) << 2) |
                              ((u32)(((u64)ptr >> 32) & 0xfu) << 28))
                           : 0u;
        tls[at++] = r->buffers[i].size;
        tls[at++] = (u32)ptr;
        tls[at++] = r->buffers[i].flags | hi;
    }
#ifndef KH_CMIF_NO_RECV
    if (recv_buffers) {
        const uintptr_t ptr = (uintptr_t)r->recv_buffer.data;
        const u32 hi = (sizeof(uintptr_t) > 4)
                           ? (((u32)(((u64)ptr >> 36) & 0xfu) << 2) |
                              ((u32)(((u64)ptr >> 32) & 0xfu) << 28))
                           : 0u;
        tls[at++] = r->recv_buffer.size;
        tls[at++] = (u32)ptr;
        tls[at++] = r->recv_buffer.flags | hi;
    }
#endif

    u32 *header = tls + ((at + 3u) & ~3u);
    header[0] = 0x49434653u; /* SFCI */
    header[1] = 0;
    header[2] = command;
    header[3] = 0;
    if (r->in && r->in_size) kh_memcpy(header + 4, r->in, r->in_size);

    const Result rc = svc_send_sync_request(session);
    if (rc) return rc;

    at = 2;
    u32 first_handle = 0;
    u32 copy_handle = 0;
    u32 move_handle = 0;
    if (tls[1] >> 31) {
        const u32 bits = tls[at++];
        if (bits & 1u) at += 2;
        const u32 ncopy = (bits >> 1) & 0xfu;
        const u32 nmove = (bits >> 5) & 0xfu;
        if (ncopy) {
            copy_handle = tls[at];
            first_handle = copy_handle;
        }
        at += ncopy;
        if (nmove) {
            move_handle = tls[at];
            if (!first_handle) first_handle = move_handle;
        }
        at += nmove;
    }

    const u32 *rheader = tls + ((at + 3u) & ~3u);
    if (rheader[0] != 0x4f434653u) return 0xdead0001u; /* SFCO */
    const Result out_rc = rheader[2];
    if (!out_rc) {
        if (r->out_handle) *r->out_handle = first_handle;
        if (r->out_copy_handle) *r->out_copy_handle = copy_handle;
        if (r->out_move_handle) *r->out_move_handle = move_handle;
        if (r->out && r->out_size) kh_memcpy(r->out, rheader + 4, r->out_size);
    }
    return out_rc;
}
