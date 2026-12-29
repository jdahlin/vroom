/* cxx-run-flags: -std=c++20 */
/* [temp.dep]: Q::template fn of a dependent Q, the argument of an alias
   template's template template-parameter that the alias hands on to a class
   template (Boost.Mp11's mp_valid_q) */
template <template <class...> class F, class... T> struct Apply {
    using type = F<T...>;
};
template <template <class...> class F, class... T>
using Applied = typename Apply<F, T...>::type;
template <class Q, class... T> using Quoted = Applied<Q::template fn, T...>;

struct Sized {
    template <class... T> struct fn {
        int count = sizeof...(T);
    };
};

int main()
{
    Quoted<Sized, int, char> two;
    Quoted<Sized> none;
    return two.count != 2 || none.count != 0;
}
