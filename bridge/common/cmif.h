#ifndef S1_COMPAT_COMMON_CMIF_H
#define S1_COMPAT_COMMON_CMIF_H

#include "types.h"

typedef struct {
    const void *data;
    u32 size;
    u32 flags;
} KhCmifBuffer;

typedef struct {
    const void *in;
    u32 in_size;
    void *out;
    u32 out_size;
    int send_pid;
    u32 copy_handle;
    const void *pointer;     /* X descriptor */
    u32 pointer_size;
    KhCmifBuffer buffers[2]; /* A descriptors */
    KhCmifBuffer recv_buffer; /* B descriptor (optional receive buffer) */
    u32 *out_handle;         /* first returned handle (copy or move) */
    u32 *out_copy_handle;
    u32 *out_move_handle;
} KhCmifRequest;

Result kh_cmif_send(u32 session, u32 command, const KhCmifRequest *r) HIDDEN;

#endif
