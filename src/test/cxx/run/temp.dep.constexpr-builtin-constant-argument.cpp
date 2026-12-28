/* [temp.dep.constexpr]: a builtin's argument that must be a constant may be
   value-dependent; its value is looked at at instantiation (Qt's
   QTypedArrayData::allocate) */
template <typename T> static T *aligned(void *p)
{
    struct Alignment {
        long header;
        T value;
    };
    return static_cast<T *>(__builtin_assume_aligned(p, alignof(Alignment)));
}

template <int Classes> static bool is_of(double d)
{
    return __builtin_isfpclass(d, Classes);
}

int main()
{
    alignas(16) int x = 4;
    if (*aligned<int>(&x) != 4)
        return 1;
    return is_of<0x0108>(1.0) && !is_of<0x0003>(1.0) ? 0 : 2;
}
