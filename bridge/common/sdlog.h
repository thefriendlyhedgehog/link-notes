#ifndef S1_COMPAT_COMMON_SDLOG_H
#define S1_COMPAT_COMMON_SDLOG_H

#include "types.h"

Result kh_sd_open_file(u32 ro, const char *path, u32 *out_file) HIDDEN;
Result kh_sd_set_size(u32 file, u64 size) HIDDEN;
Result kh_sd_write_file(u32 file, u64 offset, const void *data, u64 size) HIDDEN;
/* For long files: write the parts, then kh_sd_flush_file once. Every kh_sd_write_file waits until
 * the card has stored the data. */
Result kh_sd_write_part(u32 file, u64 offset, const void *data, u64 size) HIDDEN;
Result kh_sd_flush_file(u32 file) HIDDEN;

#endif
