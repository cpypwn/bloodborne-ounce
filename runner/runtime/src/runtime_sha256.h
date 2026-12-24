/* SHA-256 (FIPS 180-4), in one call or piece by piece. */
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t length; /* bytes so far */
    uint8_t block[64];
} BbSha256;

void bb_sha256_init(BbSha256 *s);
void bb_sha256_update(BbSha256 *s, const void *data, size_t size);
/* The digest as 64 hexadecimal digits. */
void bb_sha256_final(BbSha256 *s, char out[65]);
void bb_sha256_hex(const void *data, size_t size, char out[65]);
