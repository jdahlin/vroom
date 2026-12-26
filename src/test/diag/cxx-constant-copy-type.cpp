/* [impl.clang]: a memmove through a void * in a constant expression is of the
   objects it designates, whose type the note names */
struct Bytes {
    unsigned char held[8];
    constexpr Bytes(const void *from, unsigned n) : held{}
    {
        __builtin_memmove(held, from, n);
    }
};
constexpr Bytes one("abcdefg", 8);
