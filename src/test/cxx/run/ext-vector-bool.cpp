/* [impl.clang] ext_vector_type of bool: a bit per element (libc++'s
   __find_first_set: __builtin_convertvector to bool lanes, then
   __builtin_bit_cast to an integer of the vector's size) */
typedef int v8i __attribute__((ext_vector_type(8)));
typedef bool v8b __attribute__((ext_vector_type(8)));
typedef bool v16b __attribute__((ext_vector_type(16)));
typedef bool v3b __attribute__((ext_vector_type(3)));
static_assert(sizeof(v8b) == 1, "");
static_assert(sizeof(v16b) == 2, "");
static_assert(sizeof(v3b) == 1, "");
static_assert(alignof(v16b) == 2, "");
template <class T, unsigned long N>
using vec = T __attribute__((ext_vector_type(N)));
template <class T, unsigned long N> unsigned first_set(vec<T, N> v)
{
    using mask = vec<bool, N>;
    if constexpr (sizeof(mask) == 1)
        return __builtin_ctz(__builtin_bit_cast(unsigned char,
                                                __builtin_convertvector(v, mask)) |
                             0x100u);
    else
        return __builtin_ctz(__builtin_bit_cast(unsigned short,
                                                __builtin_convertvector(v, mask)) |
                             0x10000u);
}
int main()
{
    v8i a = {0, 0, 0, 5, 0, 1, 0, 0};
    if (first_set<int, 8>(a) != 3)
        return 1;
    v8i z = {0, 0, 0, 0, 0, 0, 0, 0};
    if (first_set<int, 8>(z) != 8)
        return 2;
    vec<short, 16> b = {};
    b[12] = 7;
    if (first_set<short, 16>(b) != 12)
        return 3;
    v8b m = __builtin_convertvector(a, v8b);
    if (!m[3] || m[2] || !m[5])
        return 4;
    return 0;
}
