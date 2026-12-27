#include "sdlog.h"
#include "arch/arch.h"
#include "cmif.h"
#include "kaihen_ro.h"
#include "mem.h"

Result kh_sd_open_file(u32 ro, const char *name, u32 *out_file) {
    static char path[0x301];
    kh_memset(path, 0, sizeof(path));
    for (u32 i = 0; name[i] && i + 1 < sizeof(path); i++) path[i] = name[i];

    u32 hen = 0, fsp = 0, sd = 0;
    *out_file = 0;

    Result rc = kh_ro_get_hen_session(ro, &hen);
    if (rc || !hen) return rc ? rc : 0xdead0010u;

    const KhCmifRequest get_fsp = {.out_handle = &fsp};
    rc = kh_cmif_send(hen, 16, &get_fsp);
    if (!rc && fsp) {
        const KhCmifRequest get_sd = {.out_handle = &sd};
        rc = kh_cmif_send(fsp, 18, &get_sd);
        if (!rc && sd) {
            const struct { u32 option, pad; u64 size; } create = {0, 0, 0};
            const KhCmifRequest make = {
                .in = &create,
                .in_size = sizeof(create),
                .pointer = path,
                .pointer_size = sizeof(path),
            };
            kh_cmif_send(sd, 0, &make); /* fails if file already exists */

            const u32 mode = 7; /* read | write | append */
            const KhCmifRequest open = {
                .in = &mode,
                .in_size = sizeof(mode),
                .pointer = path,
                .pointer_size = sizeof(path),
                .out_handle = out_file,
            };
            rc = kh_cmif_send(sd, 8, &open);
            if (!rc && *out_file) kh_sd_set_size(*out_file, 0);
            svc_close_handle(sd);
        }
        svc_close_handle(fsp);
    }
    svc_close_handle(hen);
    return rc ? rc : (*out_file ? 0 : 0xdead0011u);
}

Result kh_sd_set_size(u32 file, u64 size) {
    const KhCmifRequest r = {
        .in = &size,
        .in_size = sizeof(size),
    };
    return kh_cmif_send(file, 3, &r);
}

static Result write_at(u32 file, u64 offset, const void *data, u64 size, u32 option) {
    const struct { u32 option, pad; u64 offset, size; } at = {option, 0, offset, size};
    /* HipcBufferMode_NonSecure (flags=1) required for IFile::Write. */
    const KhCmifRequest write = {
        .in = &at,
        .in_size = sizeof(at),
        .buffers = {{data, (u32)size, 1}},
    };
    return kh_cmif_send(file, 1, &write);
}

Result kh_sd_write_file(u32 file, u64 offset, const void *data, u64 size) {
    return write_at(file, offset, data, size, 1 /* flush */);
}

Result kh_sd_write_part(u32 file, u64 offset, const void *data, u64 size) {
    return write_at(file, offset, data, size, 0);
}

Result kh_sd_flush_file(u32 file) {
    const KhCmifRequest r = {0};
    return kh_cmif_send(file, 2, &r);
}
