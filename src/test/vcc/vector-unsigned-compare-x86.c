/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* vcc-flags: -O3 */
/* The loop vectorizer's unsigned lane compares (vicmp ult/ule/ugt/uge), which
   x86-64 lowers as signed compares of the operands with the sign bit flipped
   (SSE2 has none): LLVM's AutoUpgrade.cpp, the byte-shift shuffle indices. */
int printf(const char *, ...);

__attribute__((noinline)) static void make(int *idxs, unsigned n, unsigned shift)
{
    for (unsigned l = 0; l != n; l += 16)
        for (unsigned i = 0; i != 16; ++i) {
            unsigned idx = n + i - shift;
            if (idx < n)
                idx -= n - 16;
            idxs[l + i] = idx + l;
        }
}

/* the four unsigned predicates against values around the sign bit */
__attribute__((noinline)) static void compares(const unsigned *a, const unsigned *b,
                                               unsigned *r, int n)
{
    for (int i = 0; i < n; i++)
        r[i] = (a[i] < b[i]) | (a[i] <= b[i]) << 1 | (a[i] > b[i]) << 2 |
               (a[i] >= b[i]) << 3;
}
int main(void) {
  int Idxs[64];
  unsigned long h = 0;
  for (unsigned n = 16; n <= 64; n *= 2)
    for (unsigned s = 0; s < 16; s++) {
      make(Idxs, n, s);
      for (unsigned i = 0; i < n; i++) h = h * 31 + (unsigned)Idxs[i];
    }
  static const unsigned v[8] = {0, 1, 2, 0x7fffffffu, 0x80000000u,
                                0x80000001u, 0xfffffffeu, 0xffffffffu};
  unsigned a[64], b[64], r[64];
  for (int i = 0; i < 64; i++) {
    a[i] = v[i % 8];
    b[i] = v[i / 8];
  }
  compares(a, b, r, 64);
  for (int i = 0; i < 64; i++) h = h * 31 + r[i];
  printf("%lu\n", h);
  return 0;
}
