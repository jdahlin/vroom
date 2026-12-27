/* [basic.types.general]/10: a class that inherits constructors has an implicit
   default constructor too, which is constexpr: a literal type (Boost.PFR's empty
   tuple) */
struct Empty {
};
struct Derived : Empty {
    using Empty::Empty;
};
constexpr Derived derived{};

template <class... T> struct Base {
    int held = 4;
};
template <class... T> struct Tuple : Base<T...> {
    using Base<T...>::Base;
};
template <class T> constexpr auto made()
{
    constexpr auto result = Tuple<>{};
    return result;
}

struct Written {
    int n;
    Written() : n(3) {}
    Written(int, int) : n(1) {}
};
struct No_literal : Written {
    using Written::Written;
};
static_assert(__is_literal_type(Derived));
static_assert(__is_literal_type(Tuple<int>));
static_assert(!__is_literal_type(No_literal));

int main()
{
    (void)derived;
    if (made<int>().held != 4)
        return 1;
    return No_literal().n - 3;
}
