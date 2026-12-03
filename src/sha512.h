/* SHA-512 file fingerprint */
#ifndef QP_SHA512_H
#define QP_SHA512_H
#include "platform.h"
#include <stdint.h>
typedef struct {
    uint64_t h[8];
    uint64_t len;
    unsigned char buf[128];
    size_t n;
} USha512;
void uni_sha512_hex(const unsigned char *d, size_t n, char *out129);
void usha512_init(USha512 *s);
void usha512_update(USha512 *s, const unsigned char *d, size_t n);
void usha512_hex(USha512 *s, char *out);
#endif
