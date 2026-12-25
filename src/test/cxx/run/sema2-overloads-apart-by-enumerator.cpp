/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.over.link]: expressions that name different enumerators are not
   equivalent: two templates, not one declared twice */
template <bool B, class X = void> struct If {};
template <class X> struct If<true, X> {
    using type = X;
};
enum { kA = 1, kB = 2 };

struct Visitor {
    template <class T> typename If<T::kind == kA, int>::type visit(T)
    {
        return 1;
    }
    template <class T> typename If<T::kind == kB, int>::type visit(T)
    {
        return 2;
    }
};
struct First {
    static constexpr int kind = 1;
};
struct Second {
    static constexpr int kind = 2;
};

int main()
{
    Visitor v;
    return v.visit(First()) * 10 + v.visit(Second()) - 12;
}
