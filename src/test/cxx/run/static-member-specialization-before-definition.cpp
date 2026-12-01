/* [temp.expl.spec]/7: an explicit specialization of a static data member
   declared or defined before the class template's out-of-class definition is
   never implicitly instantiated from the template; [basic.start.static]/2: a
   constinit array of class objects holding 128-bit integers is emitted as
   constant data. */
struct Wide {
    __int128 v;
    constexpr Wide(long long high, unsigned long long low)
        : v(static_cast<__int128>(static_cast<unsigned __int128>(high) << 64) |
            low) {}
};

template <class T> struct Lookup {
    static const T table[];
    static T mutable_table[];
};

template <> const int Lookup<int>::table[] = {11, 22};
template <> int Lookup<int>::mutable_table[] = {33, 44};

template <>
constinit const Wide Lookup<Wide>::table[] = {
    Wide(1, 3),
    Wide(2, 5),
};

template <class T> const T Lookup<T>::table[] = {T(7)};
template <class T> T Lookup<T>::mutable_table[] = {T(9)};

int main()
{
    if (sizeof(Lookup<int>::table) != 2 * sizeof(int))
        return 1;
    if (Lookup<int>::table[0] != 11 || Lookup<int>::table[1] != 22)
        return 2;
    if (Lookup<int>::mutable_table[0] != 33 ||
        Lookup<int>::mutable_table[1] != 44)
        return 3;
    const long *volatile lp = Lookup<long>::table;
    if (sizeof(Lookup<long>::table) != sizeof(long) || lp[0] != 7)
        return 4;
    if (Lookup<long>::mutable_table[0] != 9)
        return 5;
    if (sizeof(Lookup<Wide>::table) != 2 * sizeof(Wide))
        return 6;
    if (Lookup<Wide>::table[0].v !=
            ((static_cast<__int128>(1) << 64) | 3) ||
        Lookup<Wide>::table[1].v !=
            ((static_cast<__int128>(2) << 64) | 5))
        return 7;
    return 0;
}
