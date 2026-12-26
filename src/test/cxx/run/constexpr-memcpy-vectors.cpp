/* cxx-run-flags: -std=c++20 -w */
/* vtest-expect exit=0
   [ext:gnu_vector_size], [ext:gnu_complex]: memcpy and memmove in a constant
   expression copy every lane and both parts, through typed pointers and
   pointers to void */
constexpr void copy(void *to, const void *from, unsigned long n)
{
    __builtin_memcpy(to, from, n);
}
constexpr void move(void *to, const void *from, unsigned long n)
{
    __builtin_memmove(to, from, n);
}

template <class T, int Bytes> struct Lanes {
    typedef T Vector __attribute__((vector_size(Bytes)));
    static constexpr int count = Bytes / sizeof(T);
    struct Holder {
        int before;
        Vector vector;
    };
    static constexpr Vector made(int first)
    {
        Vector v{};
        for (int i = 0; i < count; i++)
            v[i] = static_cast<T>(first + i);
        return v;
    }
    static constexpr bool holds(const Vector &v, int first)
    {
        for (int i = 0; i < count; i++)
            if (v[i] != static_cast<T>(first + i))
                return false;
        return true;
    }
    static constexpr bool check()
    {
        Vector from = made(1), typed{}, erased{}, moved{};
        __builtin_memcpy(&typed, &from, sizeof from);
        copy(&erased, &from, sizeof from);
        move(&moved, &from, sizeof from);
        if (!holds(typed, 1) || !holds(erased, 1) || !holds(moved, 1))
            return false;
        Holder source{7, made(3)}, target{};
        copy(&target.vector, &source.vector, sizeof from);
        if (target.before || !holds(target.vector, 3))
            return false;
        Vector array[3] = {made(1), made(2), made(3)}, other[3] = {};
        copy(other, array, sizeof array);
        if (!holds(other[0], 1) || !holds(other[1], 2) || !holds(other[2], 3))
            return false;
        __builtin_memmove(array + 1, array, 2 * sizeof from);
        return holds(array[0], 1) && holds(array[1], 1) && holds(array[2], 2);
    }
};

template <class T> constexpr bool every_size()
{
    return Lanes<T, 8>::check() && Lanes<T, 16>::check() &&
           Lanes<T, 32>::check() && Lanes<T, 64>::check();
}
static_assert(every_size<signed char>());
static_assert(every_size<unsigned short>());
static_assert(every_size<int>());
static_assert(every_size<long long>());
static_assert(every_size<float>());
static_assert(every_size<double>());

template <class T> constexpr bool complex_parts()
{
    T from{1, 2}, typed{}, erased{};
    __builtin_memcpy(&typed, &from, sizeof from);
    copy(&erased, &from, sizeof from);
    return __real__ typed == 1 && __imag__ typed == 2 && __real__ erased == 1 &&
           __imag__ erased == 2;
}
static_assert(complex_parts<_Complex float>());
static_assert(complex_parts<_Complex double>());
static_assert(complex_parts<_Complex long double>());

/* scalars of two words */
constexpr bool wide_scalars()
{
    __int128 from = (static_cast<__int128>(5) << 64) | 6, to = 0;
    copy(&to, &from, sizeof from);
    long double x = 1.25L, y = 0;
    copy(&y, &x, sizeof x);
    return to == from && y == 1.25L;
}
static_assert(wide_scalars());

typedef int Four __attribute__((vector_size(16)));
constexpr int third()
{
    Four from{1, 2, 3, 4}, to{};
    copy(&to, &from, sizeof from);
    return to[2];
}
int value = third();

int main()
{
    if (value != 3)
        return 1;
    return 0;
}
