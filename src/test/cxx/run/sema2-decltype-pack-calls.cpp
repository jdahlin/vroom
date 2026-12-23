/* [dcl.type.decltype]/2: only the operand's own call, the last of a fold
   over the comma, may have a result whose destructor is deleted: the other
   calls of the expansion are at the same place, of the same function */
/* cxx-run-flags: -std=c++20 -fsema2 */
struct D {
    ~D() = delete;
};
D f(int);
D (*p)(int);
struct O {
    D operator+(int);
    D m(int);
    static D s(int);
};
template <class... T> using Named = decltype((f(T{}), ...));
template <class... T> using Left = decltype((..., f(T{})));
template <class... T> using Indirect = decltype((p(T{}), ...));
template <class... T> using Operator = decltype(((O() + T{}), ...));
template <class... T> using Member = decltype((O().m(T{}), ...));
template <class... T> using Static = decltype((O::s(T{}), ...));
template <template <class...> class R, class... T>
concept Valid = requires { typename R<T...>; };

template <template <class...> class R> int wrong()
{
    return !Valid<R, int> + Valid<R, int, int> + Valid<R, int, int, int>;
}

int main()
{
    return wrong<Named>() + wrong<Left>() + wrong<Indirect>() +
           wrong<Operator>() + wrong<Member>() + wrong<Static>();
}
