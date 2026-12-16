/* __is_trivially_constructible of a class whose default constructor is a
   template (harfbuzz's hb_pair_t): a member class asking it was refused */
template <bool B> struct enable {};
template <> struct enable<true> { typedef void type; };
template <class T> struct pair {
    T first;
    template <class U = T, typename enable<sizeof(U) != 0>::type * = nullptr>
    pair() : first() {}
};
template <class V> struct map {
    struct item_t {
        V value;
        static constexpr bool trivial = __is_trivially_constructible(V);
        bool is_real() const { return true; }
    };
    bool get() const { bool (item_t::*f)() const = &item_t::is_real; item_t i; return (i.*f)(); }
};
int main()
{
    map<pair<int>> m;
    if (map<pair<int>>::item_t::trivial || __is_trivially_constructible(pair<int>))
        return 1;
    if (!map<int>::item_t::trivial)
        return 2;
    return !m.get();
}
