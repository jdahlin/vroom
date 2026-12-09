// [abi:calls] SysV x86-64: a union of a __bf16 and its bits is INTEGER class,
// halves beside each other SSE (Highway's bfloat16_t)
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
struct Bits {
    union {
        __bf16 native;
        unsigned short bits;
    };
};
struct Halves {
    _Float16 a, b;
};
struct Mixed {
    _Float16 h;
    short s;
};

__attribute__((noinline)) Bits bits_make(unsigned short v)
{
    Bits b;
    b.bits = v;
    return b;
}
__attribute__((noinline)) unsigned short bits_get(Bits b)
{
    return b.bits;
}
__attribute__((noinline)) Halves swap(Halves h)
{
    return {h.b, h.a};
}
__attribute__((noinline)) float mixed(Mixed m)
{
    return static_cast<float>(m.h) + m.s;
}

/* a union with a vector, over 16 bytes: in memory (std::optional<__m128i>) */
typedef long Vector __attribute__((vector_size(16)));
struct Maybe {
    union {
        char none;
        Vector value;
    };
    bool engaged;
};
__attribute__((noinline)) long maybe(Maybe m)
{
    return m.engaged ? m.value[1] : -1;
}
__attribute__((noinline)) Maybe make(long a, long b)
{
    Maybe m;
    m.value = Vector{a, b};
    m.engaged = true;
    return m;
}

int main()
{
    if (maybe(make(3, 4)) != 4)
        return 3;
    if (bits_get(bits_make(0x3f80)) != 0x3f80)
        return 1;
    Halves h = swap({1.5f, 2.5f});
    if (static_cast<float>(h.a) != 2.5f || static_cast<float>(h.b) != 1.5f)
        return 2;
    return mixed({static_cast<_Float16>(0.5f), -3}) != -2.5f;
}
#else
int main()
{
    return 0;
}
#endif
