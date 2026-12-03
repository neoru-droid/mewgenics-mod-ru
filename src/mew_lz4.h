#ifndef MEW_LZ4_H
#define MEW_LZ4_H

#include <stddef.h>
#include <stdint.h>

int mew_lz4_decompress(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_cap);
int mew_lz4_compress_store(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_cap);

#endif
