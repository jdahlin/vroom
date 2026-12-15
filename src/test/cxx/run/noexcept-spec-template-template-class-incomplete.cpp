/* cxx-run-flags: -std=c++17 */
/* [temp.inst]/15: as noexcept-spec-argument-class-incomplete, the class being
   defined a specialization whose template arguments are templates
   (nlohmann::basic_json<ordered_map, ...> holding a vector of
   pair<const string, basic_json>). */
template <class A, class B> struct Pair {
    A first;
    B second;
    Pair() = default;
    Pair(const Pair &) = default;
    Pair &operator=(const Pair &p) noexcept(__is_nothrow_assignable(B &, const B &))
    {
        first = p.first;
        second = p.second;
        return *this;
    }
};
template <class T> struct Mover {
    T *p = nullptr;
    static constexpr bool nothrow_assign() { return __is_nothrow_assignable(T &, const T &); }
    void copy(const Mover &) noexcept(nothrow_assign()) {}
};
template <class K, template <class, class> class M> struct Json {
    Mover<M<K, Json>> items;
    int n = 5;
    int get() { return items.p->second.n; }
};
int main()
{
    Json<int, Pair> j;
    Pair<int, Json<int, Pair>> p;
    j.items.p = &p;
    return j.get() == 5 ? 0 : 1;
}
