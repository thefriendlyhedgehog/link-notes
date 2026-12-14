#ifndef S1_COMPAT_COMMON_SDLOG_H
#define S1_COMPAT_COMMON_SDLOG_H

#include "types.h"

Result kh_sd_open_file(u32 ro, const char *path, u32 *out_file) HIDDEN;
Result kh_sd_set_size(u32 file, u64 size) HIDDEN;
Result kh_sd_write_file(u32 file, u64 offset, const void *data, u64 size) HIDDEN;

#endif
