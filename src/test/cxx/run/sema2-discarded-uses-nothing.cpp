/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.def.odr]/2, [stmt.if]/2: an expression in a discarded statement outside a template odr-uses nothing: no definition is instantiated for it */
template <class T> int only_char(T t)
{
    static_assert(sizeof(T) == 1);
    return t;
}
template <class T> inline int variable = only_char(T());
struct Member {
    template <class T> int only_char(T t)
    {
        static_assert(sizeof(T) == 1);
        return t;
    }
};
constexpr bool enabled = false;
int taken()
{
    if constexpr (enabled) {
        Member m;
        int (*p)(int) = only_char<int>;
        return m.only_char(1) + only_char(2) + p(3) + variable<int>;
    } else {
        return only_char('a');
    }
}
int nested()
{
    if constexpr (!enabled) {
        return 1;
    } else {
        if constexpr (!enabled)
            return only_char(1);
        static int s = only_char(3L);
        return s;
    }
}
int main() { return !(taken() == 'a' && nested() == 1 && variable<char> == 0); }
