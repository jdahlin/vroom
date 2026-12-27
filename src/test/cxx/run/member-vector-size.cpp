// [ext:gnu_attributes] vector_size and mode after a member's declarator-id
// give the member its type (SIMDe's private unions, in WebKit): the class's
// layout is the vector's.
typedef unsigned U;
typedef union {
    U values __attribute__((__vector_size__(16)));
    unsigned long long words[2];
} lanes;
struct record {
    char tag;
    __attribute__((aligned(16))) int v __attribute__((vector_size(16))), scalar;
    int wide __attribute__((mode(DI)));
    inline static short shared __attribute__((vector_size(8))) = {1, 2, 3, 4};
    typedef float four __attribute__((vector_size(16)));
};
template <class T> struct holder {
    T tag;
    int v __attribute__((vector_size(16)));
};
static_assert(sizeof(lanes) == 16 && alignof(lanes) == 16);
static_assert(sizeof(record) == 48 && sizeof(record::four) == 16);
static_assert(sizeof(record::shared) == 8 && sizeof(holder<char>) == 32);

static U rotate(lanes &x)
{
    x.values[3] = 0x0 | x.values[2];
    return x.values[3] + x.values[0];
}

int main()
{
    lanes x;
    x.values = (decltype(x.values)){1, 2, 3, 4};
    if (rotate(x) != 4 || x.words[1] != (3ull << 32 | 3))
        return 1;
    record r = {};
    r.v[2] = 7;
    r.wide = 1ll << 40;
    if ((r.v + r.v)[2] != 14 || r.scalar || r.wide >> 40 != 1)
        return 2;
    holder<char> h = {};
    h.v[3] = 5;
    return h.v[3] + record::shared[3] != 9;
}
