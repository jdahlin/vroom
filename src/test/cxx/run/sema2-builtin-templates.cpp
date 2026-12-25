/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_builtin_templates] __make_integer_seq and __type_pack_element:
   with known arguments, before ::, with dependent ones substituted, and an
   invalid one in a requires-expression */
template <class T, T... V> struct seq {
    static constexpr int size = sizeof...(V);
    static constexpr T sum()
    {
        return (V + ... + T(0));
    }
};
template <class T, T N> using make = __make_integer_seq<seq, T, N>;
template <unsigned N, class... T> using at = __type_pack_element<N, T...>;

static_assert(__make_integer_seq<seq, int, 5>::sum() == 10);
static_assert(sizeof(at<1, char, long long>) == 8);
template <int N>
concept countable = requires { typename make<int, N>; };
static_assert(countable<3>);
static_assert(!countable<-1>);

template <class... T> int last(T... v)
{
    __type_pack_element<sizeof...(T) - 1, T...> r = 0;
    ((r = static_cast<decltype(r)>(v)), ...);
    return static_cast<int>(r) + static_cast<int>(sizeof r);
}

int main()
{
    make<short, 4> s;
    /* 6 + 4 + (7 + 1) */
    return s.sum() + s.size + last(1L, static_cast<char>(7)) - 18;
}
