/* (Param) as a template argument is the parameter; a dependent array bound
   that names a member is the written expression (harfbuzz). */
template <bool B, typename T = void> struct en {};
template <typename T> struct en<true, T> { typedef T type; };
template <bool B> struct c { static const bool value = B; };
template <typename T> struct isc : c<false> {};

template <typename Type, bool sorted> struct V {
    template <typename T, bool Sorted = sorted,
              typename en<(Sorted)>::type * = nullptr>
    bool bfind(const T &x) const { return x == 0; }
};

template <typename T>
auto bound(T x) -> decltype(sizeof(int[isc<T>::value ? -1 : +1]))
{
    return 4;
}

bool use(V<int, true> &v) { return v.bfind(1) && bound(1); }
// MANGLE: _Z5boundIiEDTstAqusr3iscIT_EE5valuengLi1EpsLi1E_iES0_
// MANGLE: _ZNK1VIiLb1EE5bfindIiLb1ETnPN2enIXT0_EvE4typeELPv0EEEbRKT_
