// [dcl.align], [ext:gnu_attributes] aligned: the alignment asked of
// variables (static, local, through a template's instantiation),
// data members and classes, constant and value-dependent.
using address = decltype(sizeof 0);

static bool on(const void *p, address n)
{
    address at = 0;
    __builtin_memcpy(&at, &p, sizeof at);
    return at % n == 0;
}

alignas(64) char bytes[3];
char pad = 1;
alignas(128) int scalar = 7;
__attribute__((aligned(32))) static long gnu = 5;

struct alignas(32) Wide {
    int x;
    int size() const { return sizeof(Wide); }
};
struct Trailing {
    char c;
    int size() const { return sizeof(Trailing); }
} __attribute__((aligned(16)));
struct Members {
    char a;
    alignas(16) char b;
    int c __attribute__((aligned(8)));
    alignas(Wide) char d[2];
};
static_assert(sizeof(Wide) == 32 && alignof(Wide) == 32);
static_assert(sizeof(Trailing) == 16);
static_assert(sizeof(Members) == 64 && alignof(Members) == 32);
static_assert(__builtin_offsetof(Members, b) == 16);
static_assert(__builtin_offsetof(Members, c) == 24);
static_assert(__builtin_offsetof(Members, d) == 32);

template <class T, int N> struct alignas(N * sizeof(T)) Vector {
    T values[N];
};
template <class T> struct Storage {
    char tag;
    alignas(T) unsigned char bytes[sizeof(T)];
};
static_assert(alignof(Vector<float, 4>) == 16);
static_assert(alignof(Vector<double, 8>) == 64);
static_assert(sizeof(Storage<char>) == 2 && sizeof(Storage<Wide>) == 64);

template <class T> int locals(int seed)
{
    alignas(sizeof(T) * 8) T value = seed;
    alignas(256) char raw[5];
    if (!on(&value, sizeof(T) * 8) || !on(raw, 256))
        return 0;
    return static_cast<int>(value);
}

int main()
{
    if (!on(bytes, 64) || !on(&scalar, 128) || !on(&gnu, 32))
        return 1;
    char before = 1;
    alignas(64) int local = 3;
    alignas(32) Members members;
    Wide wide{4};
    Trailing trailing{};
    if (!on(&local, 64) || !on(&members, 32) || !on(&wide, 32))
        return 2;
    if (wide.size() != 32 || trailing.size() != 16)
        return 3;
    if (locals<long>(9) != 9 || locals<short>(8) != 8)
        return 4;
    return scalar + static_cast<int>(gnu) + local + wide.x + pad + before - 21;
}
