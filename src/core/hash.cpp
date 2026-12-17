#include "core/hash.h"
#include <cstring>

// lookup3.c hashlittle (Bob Jenkins, public domain), byte-at-a-time variant, initval 0.
#define ROT(x, k) (((x) << (k)) | ((x) >> (32 - (k))))
#define MIX(a, b, c)                    \
    {                                   \
        a -= c; a ^= ROT(c, 4);  c += b; \
        b -= a; b ^= ROT(a, 6);  a += c; \
        c -= b; c ^= ROT(b, 8);  b += a; \
        a -= c; a ^= ROT(c, 16); c += b; \
        b -= a; b ^= ROT(a, 19); a += c; \
        c -= b; c ^= ROT(b, 4);  b += a; \
    }
#define FINAL(a, b, c)            \
    {                             \
        c ^= b; c -= ROT(b, 14);  \
        a ^= c; a -= ROT(c, 11);  \
        b ^= a; b -= ROT(a, 25);  \
        c ^= b; c -= ROT(b, 16);  \
        a ^= c; a -= ROT(c, 4);   \
        b ^= a; b -= ROT(a, 14);  \
        c ^= b; c -= ROT(b, 24);  \
    }

uint32_t hx_hashlittle(const char* s) {
    const uint8_t* k = (const uint8_t*)s;
    size_t length = s ? std::strlen(s) : 0;
    uint32_t a, b, c;
    a = b = c = 0xdeadbeef + (uint32_t)length + 0;
    while (length > 12) {
        a += k[0] + ((uint32_t)k[1] << 8) + ((uint32_t)k[2] << 16) + ((uint32_t)k[3] << 24);
        b += k[4] + ((uint32_t)k[5] << 8) + ((uint32_t)k[6] << 16) + ((uint32_t)k[7] << 24);
        c += k[8] + ((uint32_t)k[9] << 8) + ((uint32_t)k[10] << 16) + ((uint32_t)k[11] << 24);
        MIX(a, b, c);
        length -= 12;
        k += 12;
    }
    switch (length) {
        case 12: c += (uint32_t)k[11] << 24; /* fallthrough */
        case 11: c += (uint32_t)k[10] << 16; /* fallthrough */
        case 10: c += (uint32_t)k[9] << 8;   /* fallthrough */
        case 9:  c += k[8];                  /* fallthrough */
        case 8:  b += (uint32_t)k[7] << 24;  /* fallthrough */
        case 7:  b += (uint32_t)k[6] << 16;  /* fallthrough */
        case 6:  b += (uint32_t)k[5] << 8;   /* fallthrough */
        case 5:  b += k[4];                  /* fallthrough */
        case 4:  a += (uint32_t)k[3] << 24;  /* fallthrough */
        case 3:  a += (uint32_t)k[2] << 16;  /* fallthrough */
        case 2:  a += (uint32_t)k[1] << 8;   /* fallthrough */
        case 1:  a += k[0]; break;
        case 0:  return c;
    }
    FINAL(a, b, c);
    return c;
}
