/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw */
/* cxx-run-flags: -mavx512f -mavx512bw -mavx512vl -mavx512dq */
/* A choice by the bits of a mask, (t & m) | (e & ~m), is one operation (VIR's vbitsel;
   and, or and xor of vectors of 32 and 64 bytes): with the
   result in the register of each operand in turn, and operands read again afterwards. */
extern "C" int printf(const char *, ...);
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef float F8 __attribute__((vector_size(32)));
typedef int I8 __attribute__((vector_size(32)));
typedef float F16 __attribute__((vector_size(64)));
typedef int I16 __attribute__((vector_size(64)));

template <class F, class I> [[gnu::noinline]] F smaller(F a, F b)
{
    I c = a < b;
    return (F)(((I)a & c) | ((I)b & ~c));
}
/* the result where the second, the third and the mask arrive */
template <class F, class I> [[gnu::noinline]] I set_second(I, I set, I mask, I clear)
{
    return (set & mask) | (clear & ~mask);
}
template <class F, class I> [[gnu::noinline]] I mask_first(I mask, I set, I clear)
{
    return (mask & set) | (~mask & clear);
}
template <class F, class I> [[gnu::noinline]] I clear_first(I clear, I set, I mask)
{
    return (~mask & clear) | (set & mask);
}
template <class F, class I> [[gnu::noinline]] I set_first(I set, I clear, I mask)
{
    return (set & mask) | (clear & ~mask);
}
/* every operand read again afterwards */
template <class F, class I> [[gnu::noinline]] I read_again(I set, I clear, I mask)
{
    I r = (set & mask) | (clear & ~mask);
    return r + set * 3 + clear * 5 + mask * 7;
}
template <class F, class I> [[gnu::noinline]] I one_value(I set, I mask)
{
    return (set & mask) | (set & ~mask);
}
template <class F, class I> [[gnu::noinline]] F positive(F a)
{
    F z{};
    I c = z < a;
    return (F)(((I)a & c) | ((I)z & ~c));
}
/* not a choice: two masks, the same mask twice */
template <class F, class I> [[gnu::noinline]] I two_masks(I set, I clear, I mask, I other)
{
    return (set & mask) | (clear & ~other);
}
template <class F, class I> [[gnu::noinline]] I same_mask(I set, I clear, I mask)
{
    return (set & mask) | (clear & mask);
}

template <class I> void show(const char *name, I v)
{
    printf("%s", name);
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++)
        printf(" %08x", (unsigned)v[i]);
    printf("\n");
}
template <class F, class I> void run()
{
    I set{}, clear{}, mask{}, other{};
    F a{}, b{};
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) {
        set[i] = (int)(0x12345678u + i * 0x01010101u);
        clear[i] = (int)(0x0fedcba9u - i * 0x00110011u);
        mask[i] = (int)(0x00ff0f33u << (i % 5));
        other[i] = (int)(0xf0f0aa55u >> (i % 3));
        a[i] = (float)(int)(i * 7 % 5) - 1.5f;
        b[i] = (float)(int)(i * 3 % 4) - 2.0f;
    }
    b[1] = __builtin_nanf(""); /* unordered: the second operand */
    show("smaller", (I)smaller<F, I>(a, b));
    show("set second", set_second<F, I>(other, set, mask, clear));
    show("mask first", mask_first<F, I>(mask, set, clear));
    show("clear first", clear_first<F, I>(clear, set, mask));
    show("set first", set_first<F, I>(set, clear, mask));
    show("read again", read_again<F, I>(set, clear, mask));
    show("one value", one_value<F, I>(set, mask));
    show("positive", (I)positive<F, I>(a));
    show("two masks", two_masks<F, I>(set, clear, mask, other));
    show("same mask", same_mask<F, I>(set, clear, mask));
}

int main()
{
    run<F4, I4>();
    run<F8, I8>();
    run<F16, I16>();
}
