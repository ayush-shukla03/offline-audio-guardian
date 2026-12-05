/* blobs.c - see blobs.h */
#include <stdint.h>
#include "blob_map.h"
#include "blobs.h"

static uint32_t crc32(const uint8_t *p, uint32_t n)      /* same as zlib.crc32 */
{
    uint32_t c = 0xFFFFFFFFu, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

int blob_ok(int i)
{
    static const uintptr_t addr[BLOB_COUNT] = { BLOB1_ADDR, BLOB2_ADDR, BLOB3_ADDR };
    static const uint32_t  len[BLOB_COUNT]  = { BLOB1_LEN, BLOB2_LEN, BLOB3_LEN };
    static const uint32_t  crc[BLOB_COUNT]  = { BLOB1_CRC, BLOB2_CRC, BLOB3_CRC };
    const uint32_t *h;
    if (i < 1 || i > BLOB_COUNT) return 0;
    h = (const uint32_t *)addr[i - 1];
    if (h[0] != BLOB_MAGIC || h[1] != (uint32_t)i || h[2] != len[i - 1] || h[3] != crc[i - 1]) return 0;
    return crc32((const uint8_t *)&h[4], len[i - 1]) == crc[i - 1];
}
