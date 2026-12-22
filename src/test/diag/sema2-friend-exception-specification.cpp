/* diag-vxx-flags: -std=c++20 -fsema2 -fexceptions */
/* [class.mem]/6: a friend's noexcept-specifier is a complete-class context:
   it names members declared after it, as a member function's does; the last
   assertion fails, as with clang */
struct S {
    friend int defined(S &s, int b) noexcept(sizeof(b) == 4 && noexcept(s.f()))
    {
        return s.value + b;
    }
    friend int declared(S &s) noexcept(noexcept(s.f()));
    friend int laxer(S &s) noexcept(noexcept(s.f()) && sizeof(s.value) == 1);
    int f() noexcept
    {
        return value;
    }
    int value = 3;
};
int declared(S &s) noexcept
{
    return s.f() * 2;
}
int laxer(S &s)
{
    return s.f() * 3;
}

int main()
{
    S s;
    static_assert(noexcept(defined(s, 1)));
    static_assert(noexcept(declared(s)));
    static_assert(!noexcept(laxer(s)));
    static_assert(noexcept(laxer(s)), "laxer may throw");
    return (defined(s, 1) != 4 || declared(s) != 6 || laxer(s) != 9);
}
