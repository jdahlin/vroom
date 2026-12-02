/* [lex.ext]/3: a user-defined integer literal with only a raw literal
   operator is the call operator "" X("n"), n the spelling without the
   suffix (digit separators kept), also in a constant expression; the
   value may exceed 64 bits (llvm-libc's _u128 in V8) */
struct U { unsigned long long lo, hi; };
constexpr U operator""_u128(const char *x) {
  U u{0, 0};
  for (const char *p = x + 2; *p; p++) {
    if (*p == '\'') continue;
    unsigned d = *p - '0';
    if (*p >= 'a') d = *p - 'a' + 10;
    u.hi = (u.hi << 4) | (u.lo >> 60);
    u.lo = (u.lo << 4) | d;
  }
  return u;
}
constexpr U big = 0x80000000'00000000'00000000'00000001_u128;
static_assert(big.hi == 0x8000000000000000ull && big.lo == 1);
int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
int operator""_len(const char *s) { return len(s); }
int main() {
  if (big.lo != 1) return 1;
  if (1'000_len != 5) return 2;
  return 0;
}
