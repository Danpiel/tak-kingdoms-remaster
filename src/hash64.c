#include <stdint.h>
#include <string.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
__declspec(dllexport) u64 hash64(const void *p, size_t n, u64 h) {
    const u8 *b = (const u8 *)p;
    while (n >= 8) { u64 v; memcpy(&v, b, 8); h = (h ^ v) * 0xff51afd7ed558ccdull; h ^= h >> 32; b += 8; n -= 8; }
    u64 v = 0; memcpy(&v, b, n); h = (h ^ v ^ n) * 0xc4ceb9fe1a85ec53ull; return h ^ (h >> 29);
}
