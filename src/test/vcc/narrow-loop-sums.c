/* sums of 8 and 16 bits that a loop adds a constant to, which are a product (delete-loops): as
   the loop computes them, for every count, with a loop of no rounds too */
#define SUMS(T, name, c)                                                       \
    __attribute__((noinline)) T name(int n, T s) { for (int i = 0; i < n; i++) s += c; return s; } \
    __attribute__((noinline)) T name##_down(int n, T s) { for (int i = 0; i < n; i++) s -= c; return s; } \
    __attribute__((noinline)) T name##_slow(int n, T s, volatile T *each, int down) \
    { for (int i = 0; i < n; i++) { if (down) s -= *each; else s += *each; } return s; }
SUMS(signed char, sc, 2)
SUMS(unsigned char, uc, 29)
SUMS(short, ss, -7)
SUMS(unsigned short, us, 1001)
SUMS(int, si, 3)

#define CHECK(T, name, c, from)                                                \
    { volatile T each = c;                                                     \
      if (name(n, from) != name##_slow(n, from, &each, 0)) return __LINE__;    \
      if (name##_down(n, from) != name##_slow(n, from, &each, 1)) return __LINE__; }
int main(void)
{
    for (int n = -1; n < 70000; n += 1 + (n > 0) * n) {
        CHECK(signed char, sc, 2, -128)
        CHECK(unsigned char, uc, 29, 255)
        CHECK(short, ss, -7, 32767)
        CHECK(unsigned short, us, 1001, 65535)
        CHECK(int, si, 3, -9)
    }
    return 0;
}
