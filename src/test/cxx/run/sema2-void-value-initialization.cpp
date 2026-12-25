/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.type.conv]/2: T() and T{} of a T that is cv void, in a template, and
   an empty pack folded over a comma ([temp.variadic]/10) */
template <class R> struct Hook {
    static R dummy()
    {
        return R();
    }
    static R braced()
    {
        return R{};
    }
};
template <class T> auto deduced() -> decltype(T())
{
    return T();
}
template <class... T> void each(int &count, T... by)
{
    (..., void(count += by));
}

int main()
{
    int count = 0;
    Hook<void>::dummy();
    Hook<void>::braced();
    deduced<const void>();
    each(count);
    each(count, 1, 2);
    void (*hook)() = Hook<void>::dummy;
    hook();
    return Hook<int>::dummy() + Hook<int>::braced() + count - 3;
}
