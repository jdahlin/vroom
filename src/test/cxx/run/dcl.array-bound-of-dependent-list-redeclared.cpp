/* [dcl.array]/8, [depr.static.constexpr]: a static data member of a class
   template, an array whose bound its dependent initializer in the class
   gives, declared again outside (Boost.Unordered's prime_fmod_size) */
template <class T> struct Table {
    static constexpr int sizes[] = {7, 11, 13};
    template <int I, int Size> static constexpr int position(int hash)
    {
        return hash % Size + I;
    }
    static constexpr int (*positions[])(int) = {
        position<0, sizes[0]>, position<100, sizes[1]>, position<200, sizes[2]>};
    static constexpr int widths[] = {sizeof(T), T(3)};
};
template <class T> constexpr int Table<T>::sizes[];
template <class T> constexpr int (*Table<T>::positions[])(int);
template <class T> constexpr int Table<T>::widths[];

int main()
{
    if (Table<char>::positions[1](15) != 104)
        return 1;
    if (sizeof(Table<char>::positions) != 3 * sizeof(int (*)(int)))
        return 2;
    const int *width = Table<short>::widths;
    return width[0] != 2 || width[1] != 3 || sizeof(Table<int>::widths) != 8;
}
