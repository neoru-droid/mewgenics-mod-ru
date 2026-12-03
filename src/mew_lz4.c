#include "mew_lz4.h"
#include <string.h>

int mew_lz4_decompress(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_cap) {
    size_t ip = 0, op = 0;
    while (ip < src_len) {
        uint8_t tok = src[ip++];
        size_t lit = (size_t)(tok >> 4);
        if (lit == 15) {
            while (ip < src_len) {
                uint8_t b = src[ip++];
                lit += b;
                if (b != 255) break;
            }
        }
        if (ip + lit > src_len || op + lit > dst_cap) return -1;
        if (lit > 0) {
            memcpy(dst + op, src + ip, lit);
            ip += lit;
            op += lit;
        }
        if (ip >= src_len) break;
        if (ip + 2 > src_len) return -1;
        size_t off = (size_t)src[ip] | ((size_t)src[ip + 1] << 8);
        ip += 2;
        if (off == 0 || off > op) return -1;
        size_t mlen = (size_t)(tok & 0x0F) + 4;
        if ((tok & 0x0F) == 15) {
            while (ip < src_len) {
                uint8_t b = src[ip++];
                mlen += b;
                if (b != 255) break;
            }
        }
        if (op + mlen > dst_cap) return -1;
        for (size_t k = 0; k < mlen; k++) {
            dst[op] = dst[op - off];
            op++;
        }
    }
    return (int)op;
}

/* Valid LZ4 literals-only block encoder: 100% spec-compliant and lossless for any cat record (~1KB). */
int mew_lz4_compress_store(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_cap) {
    if (src_len == 0) return 0;
    size_t op = 0;
    if (src_len < 15) {
        if (1 + src_len > dst_cap) return -1;
        dst[op++] = (uint8_t)(src_len << 4);
    } else {
        size_t rem = src_len - 15;
        size_t extra = rem / 255 + 1;
        if (1 + extra + src_len > dst_cap) return -1;
        dst[op++] = 0xF0;
        while (rem >= 255) {
            dst[op++] = 255;
            rem -= 255;
        }
        dst[op++] = (uint8_t)rem;
    }
    memcpy(dst + op, src, src_len);
    op += src_len;
    return (int)op;
}
