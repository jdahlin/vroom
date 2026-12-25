/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/8, [impl.clang]: a call of non-static members of the current instantiation whose arguments convert to no parameter is an error of the instantiation, if there is one: a discarded statement has none */
struct Base {
    int of_base(char *) { return 0; }
};
template <class D> struct Ops : Base {
    int change(char *) { return 0; }
    int over(char *) { return 0; }
    int over(char *, int) { return 0; }
    template <class U> int member(char *, U) { return 0; }
    int f(int a)
    {
        if constexpr (sizeof(int) == 4)
            return a;
        else
            return change(a) + this->change(a) + over(a) + member(a, a) + of_base(a);
    }
    int never(int a) { return change(a); }
};
int main()
{
    Ops<char> o;
    return o.f(0);
}
