// [expr.unary.op]/9 the negation of a comparison of floating-point numbers holds for a NaN.
extern "C" int printf(const char *, ...);

template <class T> __attribute__((noinline)) int negated(T a, T b)
{
    return !(a > b) | !(a >= b) << 1 | !(a < b) << 2 | !(a <= b) << 3 | !(a == b) << 4 | !(a != b) << 5;
}
template <class T> __attribute__((noinline)) int ordered(T a, T b) { return !__builtin_isunordered(a, b); }
template <class T> __attribute__((noinline)) int greater(T a, T b) { return !(a > b); }
template <class T> __attribute__((noinline)) int less(T a, T b) { return !(a < b); }
template <class T> __attribute__((noinline)) int both(T a, T b, int *p)
{
    int c = a >= b;
    *p = c;
    return !c;
}

template <class T> void show()
{
    const T values[] = {T(1), T(2), T(-0.0), T(0), T(__builtin_nan("")), T(__builtin_inf())};
    for (T a : values)
        for (T b : values) {
            int c = 0;
            const int d = both(a, b, &c);
            printf("%02x%d%d%d%d%d ", negated(a, b), ordered(a, b), greater(a, b), less(a, b), c, d);
        }
    printf("\n");
}

int main()
{
    show<float>();
    show<double>();
}
