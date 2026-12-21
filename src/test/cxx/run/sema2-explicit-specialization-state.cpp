/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.expl.spec]/1: an explicit specialization's definition is its
   own: a recursive call in its body names the specialization being
   defined and instantiates nothing from the template (whose body would be
   ill-formed for int); /14: of a constexpr template, a specialization
   declared without constexpr is not constexpr (an ordinary function,
   emitted here); [namespace.def]/7: one of an inline namespace's template
   declared in the enclosing namespace; [temp.explicit]/2: an explicit
   instantiation definition */
template <class T> int f(T x) { return x.bad(); }
template <> int f(int x)
{
    if (x)
        return f(x - 1) + 2;
    return 1;
}

template <class T> constexpr int c(T x) { return x; }
template <> int c(int x) { return x * 10; }

namespace N {
inline namespace I {
template <class T> int h(T) { return 1; }
} // namespace I
template <> int h(int) { return 2; }
} // namespace N

template <class T> int g(T x) { return x + 1; }
template int g(int);

int main()
{
    int wrong = 0;
    wrong += f(3) != 7;
    wrong += g(4) != 5;
    int ten = 1;
    wrong += c(ten) != 10;
    wrong += N::h(0) != 2;
    return wrong;
}
