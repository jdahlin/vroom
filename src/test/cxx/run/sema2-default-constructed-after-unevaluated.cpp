/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.def.odr]/2: a default construction named in an unevaluated operand
   first, as a container's traits name a nested class's while the class
   around it is defined, uses nothing; the one the program makes defines the
   constructors of the members then */
struct Pointer {
    int *to;
    template <class D = int> Pointer() noexcept : to(nullptr) {}
};
template <class X> concept Made = requires { X(); };
template <class X> struct Holder {
    static constexpr bool value = Made<X>;
};

struct Table {
    struct Entry {
        Pointer data;
        int width = 0;
    };
    static constexpr bool made = Holder<Entry>::value;
    Entry *make()
    {
        return new Entry();
    }
};

int main()
{
    Table::Entry *entry = Table().make();
    int bad = entry->data.to != nullptr || entry->width != 0;
    delete entry;
    return bad;
}
