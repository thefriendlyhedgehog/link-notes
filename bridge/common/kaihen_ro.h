#ifndef S1_COMPAT_COMMON_KAIHEN_RO_H
#define S1_COMPAT_COMMON_KAIHEN_RO_H

#include "types.h"

/* Stock kaiHEN ldr:ro IPC commands. */
enum {
    KhRoCmd_GetHomebrewSession = 65004,
    KhRoCmd_MapJitCode         = 65010,
    KhRoCmd_AllocJitAlias      = 65013,
    KhRoCmd_PublishJitAlias    = 65014,
    KhRoCmd_WriteCode          = 65018,
    KhRoCmd_AttachProcess      = 65019,
};

Result kh_ro_attach(u32 ro) HIDDEN;
#ifndef KH_RO_NO_DIRECT_SM
Result kh_ro_open(u32 *out_ro) HIDDEN;
#endif
Result kh_ro_write_code(u32 ro, u64 addr, const void *data, u32 size) HIDDEN;
Result kh_ro_map_jit(u32 ro, u64 dst, u64 src, u64 size) HIDDEN;
Result kh_ro_alloc_jit_alias(u32 ro, u64 dst, u64 size) HIDDEN;
Result kh_ro_publish_jit_alias(u32 ro, u64 dst, u64 offset, const void *src, u64 size) HIDDEN;
Result kh_ro_get_hen_session(u32 ro, u32 *out_hen) HIDDEN;

static inline Result kh_ro_write_u32(u32 ro, u64 addr, u32 word) {
    return kh_ro_write_code(ro, addr, &word, sizeof(word));
}

#endif
