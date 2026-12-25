/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.const]: a constant object with a union whose active member is an empty
// class, or that has none, is read again as a constant (an empty optional)
struct Empty {
};
template <class T> struct Storage {
    union Held {
        Empty empty;
        T value;
        constexpr Held() : empty() {}
        constexpr Held(T v) : value(v) {}
    };
    Held held;
    bool engaged = false;
    constexpr Storage() {}
    constexpr Storage(T v) : held(v), engaged(true) {}
};
union Bare {
    int n;
    constexpr Bare() {}
};
struct Info {
    int kind;
    Storage<int> category;
    Bare bare;
};
struct Table {
    Info rows[2];
    constexpr const Info &operator[](int i) const { return rows[i]; }
};
struct Model {
    static constexpr Table table{{{3, {}, {}}, {4, 5, {}}}};
};
template <class M, int I> constexpr int category()
{
    constexpr auto row = M::table[I];
    if constexpr (row.category.engaged)
        return row.category.held.value;
    else
        return -row.kind;
}
static_assert(Model::table[0].kind == 3);
template <int N> int read()
{
    return N;
}

int main()
{
    if (read<category<Model, 0>()>() != -3 || category<Model, 1>() != 5)
        return 1;
    return Model::table.rows[0].category.engaged;
}
