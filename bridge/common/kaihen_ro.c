#include "kaihen_ro.h"
#include "arch/arch.h"
#include "cmif.h"

static Result ro_send_pid(
    u32 ro, u32 cmd,
    const void *in, u32 in_size,
    u32 copy_handle,
    const void *b0, u32 b0_sz,
    const void *b1, u32 b1_sz,
    u32 *out_handle
) {
    const KhCmifRequest r = {
        .in = in,
        .in_size = in_size,
        .send_pid = 1,
        .copy_handle = copy_handle,
        .buffers = {
            {b0, b0_sz, 0},
            {b1, b1_sz, 0},
        },
        .out_handle = out_handle,
    };
    return kh_cmif_send(ro, cmd, &r);
}

Result kh_ro_attach(u32 ro) {
    const u64 pid = 0;
    return ro_send_pid(ro, KhRoCmd_AttachProcess, &pid, sizeof(pid), CUR_PROCESS_HANDLE, NULL, 0, NULL, 0, NULL);
}

#ifndef KH_RO_NO_DIRECT_SM
Result kh_ro_open(u32 *out_ro) {
    u32 ro = 0;
    *out_ro = 0;
    _ZN2nn2sm10InitializeEv();
    Result rc = kh_sm_get_service_handle(&ro, "ldr:ro", 6);
    if (rc) return rc;

    rc = kh_ro_attach(ro);
    if (rc) {
        svc_close_handle(ro);
        return rc;
    }
    *out_ro = ro;
    return 0;
}
#endif

Result kh_ro_write_code(u32 ro, u64 addr, const void *data, u32 size) {
    const struct { u64 pid, count; } in = {0, 1};
    const struct { u64 addr; u32 size, flags; } range = {addr, size, 0};
    return ro_send_pid(ro, KhRoCmd_WriteCode, &in, sizeof(in), 0, &range, sizeof(range), data, size, NULL);
}

Result kh_ro_map_jit(u32 ro, u64 dst, u64 src, u64 size) {
    const struct { u64 pid, dst, src, size; } in = {0, dst, src, size};
    return ro_send_pid(ro, KhRoCmd_MapJitCode, &in, sizeof(in), 0, NULL, 0, NULL, 0, NULL);
}

Result kh_ro_alloc_jit_alias(u32 ro, u64 dst, u64 size) {
    const struct { u64 pid, dst, size; } in = {0, dst, size};
    return ro_send_pid(ro, KhRoCmd_AllocJitAlias, &in, sizeof(in), 0, NULL, 0, NULL, 0, NULL);
}

Result kh_ro_publish_jit_alias(u32 ro, u64 dst, u64 offset, const void *src, u64 size) {
    const struct { u64 pid, dst, offset, size; } in = {0, dst, offset, size};
    return ro_send_pid(ro, KhRoCmd_PublishJitAlias, &in, sizeof(in), 0, src, (u32)size, NULL, 0, NULL);
}

Result kh_ro_get_hen_session(u32 ro, u32 *out_hen) {
    const u64 pid = 0;
    *out_hen = 0;
    return ro_send_pid(ro, KhRoCmd_GetHomebrewSession, &pid, sizeof(pid), 0, NULL, 0, NULL, 0, out_hen);
}
