/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.variadic]/5: a pack named in the template arguments of a
// qualified name of an unknown specialization is expanded by the ellipsis
// behind the call of it
struct Sizes {
    template <class T> static constexpr int of() { return sizeof(T); }
};
struct list {
    int values[3];
};
template <class Holder> struct Table {
    using Named = Holder;
    template <class... Args> static constexpr list made()
    {
        return {{Named::template of<Args>()...}};
    }
};

int main()
{
    constexpr list sizes = Table<Sizes>::made<char, short, int>();
    return sizes.values[0] == 1 && sizes.values[1] == 2 && sizes.values[2] == 4
               ? 0
               : 1;
}
