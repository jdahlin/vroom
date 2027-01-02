/* [impl.clang] Apple's arm64: a vector of at most 4 bytes is an i32 argument
 * whatever its size, so each on the stack takes 4 bytes: not its own size, as
 * a scalar there, and not a whole word, as a class.  (vcc refused those
 * of fewer than 4 bytes.)
 *
 * TARGET: arm64-apple-macos11
 * LEVEL: -O0 -O1 -O2 -O3
 * FLAGS: -std=c++20 -fvir-verify
 * TEXT: _chars_take: \tld(r\tw\d+, \[x29, #20|p\tw\d+, w\d+, \[x29, #16)\]\n
 * TEXT: _chars_take: \tld(r|p\tw\d+,)\t? ?w\d+, \[x29, #28\]\n
 * TEXT: _chars_take: \tld(r\tw\d+, \[x29, #32|p\tw\d+, w\d+, \[x29, #28)\]\n
 * TEXT: _chars_give: \tst(r\tw\d+, \[sp, #4|p\tw\d+, w\d+, \[sp)\]\n
 * TEXT: _chars_give: \tst(r|p\tw\d+,)\t? ?w\d+, \[sp, #12\]\n
 * TEXT: _chars_give: \tst(r\tw\d+, \[sp, #16|p\tw\d+, w\d+, \[sp, #12)\]\n
 * TEXT: _triple_take: \tld(r\tw\d+, \[x29, #20|p\tw\d+, w\d+, \[x29, #16)\]\n
 * TEXT: _triple_take: \tld(r|p\tw\d+,)\t? ?w\d+, \[x29, #28\]\n
 * TEXT: _triple_take: \tld(r\tw\d+, \[x29, #32|p\tw\d+, w\d+, \[x29, #28)\]\n
 * TEXT: _triple_give: \tst(r\tw\d+, \[sp, #4|p\tw\d+, w\d+, \[sp)\]\n
 * TEXT: _triple_give: \tst(r|p\tw\d+,)\t? ?w\d+, \[sp, #12\]\n
 * TEXT: _triple_give: \tst(r\tw\d+, \[sp, #16|p\tw\d+, w\d+, \[sp, #12)\]\n
 * TEXT: _bits_take: \tld(r\tw\d+, \[x29, #20|p\tw\d+, w\d+, \[x29, #16)\]\n
 * TEXT: _bits_take: \tld(r|p\tw\d+,)\t? ?w\d+, \[x29, #28\]\n
 * TEXT: _bits_take: \tld(r\tw\d+, \[x29, #32|p\tw\d+, w\d+, \[x29, #28)\]\n
 * TEXT: _bits_give: \tst(r\tw\d+, \[sp, #4|p\tw\d+, w\d+, \[sp)\]\n
 * TEXT: _bits_give: \tst(r|p\tw\d+,)\t? ?w\d+, \[sp, #12\]\n
 * TEXT: _bits_give: \tst(r\tw\d+, \[sp, #16|p\tw\d+, w\d+, \[sp, #12)\]\n
 */
typedef signed char Chars __attribute__((ext_vector_type(1)));
typedef unsigned char Triple __attribute__((ext_vector_type(3)));
typedef bool Bits __attribute__((ext_vector_type(8)));

/* (x0 to x7 are taken: a at 0, b 4, c 8, d 12, e 16) */
#define CHECK(NAME, V)                                                         \
    extern "C" void NAME##_take(V *out, int *sum, int i, int j, int k, int l, int m,  \
                     int n, V a, V b, char c, V d, int e)                      \
    {                                                                          \
        out[0] = a;                                                            \
        out[1] = b;                                                            \
        out[2] = d;                                                            \
        *sum = i + j + k + l + m + n + c + e;                                  \
    }                                                                          \
    extern "C" void NAME##_callee(int, int, int, int, int, int, int, int, V, V, char, \
                       V, int);                                                \
    extern "C" void NAME##_give(V *from)                                              \
    {                                                                          \
        NAME##_callee(0, 1, 2, 3, 4, 5, 6, 7, from[0], from[1], 8, from[2],    \
                      9);                                                      \
    }

CHECK(chars, Chars)
CHECK(triple, Triple)
CHECK(bits, Bits)
