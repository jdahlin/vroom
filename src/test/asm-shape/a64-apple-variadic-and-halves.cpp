/* [impl.clang] Apple's arm64: va_list is a pointer to the next argument on
 * the stack, in whole words (a class over 16 bytes by address); named
 * arguments on the stack are packed to their size, halves to 2 bytes;
 * long double is double.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z5stackffffffffDF16_DF16_DF16_: \[x29, #18\]
 * MATCH: __Z6calleru6__bf16: strh\tw\d+, \[sp, #2\]
 * MATCH: __Z3sumiz: add\tx\d+, x\d+, #(0x)?10\n|add\tx\d+, x\d+, #(0x)?16\n
 * MATCH: __Z4copyPcz: bl\t_vsnprintf
 * MATCH: __Z5twicee: \.inst\t0x1e6[0-9a-f]28[0-9a-f]{2}\n
 */
extern "C" int vsnprintf(char *, unsigned long, const char *, __builtin_va_list);

struct Big {
    long a, b, c;
};

_Float16 stack(float, float, float, float, float, float, float, float,
               _Float16 a, _Float16 b, _Float16)
{
    return a + b;
}

void sink(float, float, float, float, float, float, float, float, __bf16,
          __bf16);

void caller(__bf16 h)
{
    sink(0, 0, 0, 0, 0, 0, 0, 0, h, h);
}

long sum(int n, ...)
{
    __builtin_va_list ap, other;
    __builtin_va_start(ap, n);
    __builtin_va_copy(other, ap);
    long s = __builtin_va_arg(ap, int);
    s += static_cast<long>(__builtin_va_arg(ap, long double));
    s += __builtin_va_arg(other, Big).c;
    __builtin_va_end(ap);
    return s;
}

void copy(char *out, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, out);
    vsnprintf(out, 8, "%d", ap);
    __builtin_va_end(ap);
}

long double twice(long double v)
{
    return v + v;
}
