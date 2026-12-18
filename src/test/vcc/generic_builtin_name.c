/* _Generic selecting a builtin by name, then called (qemu's gen-vdso.c bswaps): clang accepts it */
#include <stdint.h>
#define bswap_(p) _Generic(*(p), uint16_t: __builtin_bswap16, uint32_t: __builtin_bswap32, uint64_t: __builtin_bswap64)
#define bswaps(p) (*(p) = bswap_(p)(*(p)))
int main(void) { uint16_t a = 0x1234; uint32_t b = 0x12345678; uint64_t c = 0x123456789abcdef0ull;
  bswaps(&a); bswaps(&b); bswaps(&c);
  return !(a == 0x3412 && b == 0x78563412 && c == 0xf0debc9a78563412ull); }
