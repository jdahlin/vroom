// [ext:clang_builtin_templates] __make_integer_seq through alias templates
// whose length argument is a value-dependent expression (sizeof...(T)),
// named in a member function body.
template <class T, T... I>
struct seq {
    static constexpr unsigned long size() { return sizeof...(I); }
};
template <unsigned long N>
using make = __make_integer_seq<seq, unsigned long, N>;
template <class... T>
using index_for = make<sizeof...(T)>;

template <class... N>
unsigned long count(seq<unsigned long, 0>) { return 0; }
template <unsigned long... N>
unsigned long length(seq<unsigned long, N...> s)
{
    return s.size();
}

template <class... T>
struct tup {
    unsigned long f() { return length(index_for<T...>()); }
};

int main()
{
    tup<int, char, long> t;
    if (t.f() != 3)
        return 1;
    if (tup<>().f() != 0)
        return 2;
    return 0;
}
