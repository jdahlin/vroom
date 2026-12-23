/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.fct.def.general]/8: __PRETTY_FUNCTION__ of constructors, destructors and
   conversion functions whose declarations have decl-specifiers
   ([class.ctor.general]/1: they name no return type), as clang writes it */
static const char *seen;

static bool is(const char *expected)
{
    const char *s = seen;
    while (*s && *s == *expected) {
        s++;
        expected++;
    }
    return *s == *expected;
}

namespace N
{
struct B {
};
struct S {
    explicit S(int)
    {
        seen = __PRETTY_FUNCTION__;
    }
    inline S(long)
    {
        seen = __PRETTY_FUNCTION__;
    }
    S(char) noexcept
    {
        seen = __PRETTY_FUNCTION__;
    }
    virtual ~S()
    {
        seen = __PRETTY_FUNCTION__;
    }
    explicit operator bool() const
    {
        seen = __PRETTY_FUNCTION__;
        return true;
    }
    inline operator int()
    {
        seen = __PRETTY_FUNCTION__;
        return 0;
    }
    virtual operator char()
    {
        seen = __PRETTY_FUNCTION__;
        return 0;
    }
    operator const B *() volatile
    {
        seen = __PRETTY_FUNCTION__;
        return nullptr;
    }
};
template <class T> struct C {
    explicit C(T)
    {
        seen = __PRETTY_FUNCTION__;
    }
    template <class U> inline C(T, U)
    {
        seen = __PRETTY_FUNCTION__;
    }
    explicit operator T() const
    {
        seen = __PRETTY_FUNCTION__;
        return T();
    }
    template <class U> inline operator U *()
    {
        seen = __PRETTY_FUNCTION__;
        return nullptr;
    }
};
struct O {
    O();
    explicit operator long() const;
};
inline O::O()
{
    seen = __PRETTY_FUNCTION__;
}
inline O::operator long() const
{
    seen = __PRETTY_FUNCTION__;
    return 0;
}
} // namespace N

int main()
{
    {
        N::S a(1);
        if (!is("N::S::S(int)"))
            return 1;
        N::S b(1L);
        if (!is("N::S::S(long)"))
            return 2;
        N::S c('c');
        if (!is("N::S::S(char)"))
            return 3;
        (void)a.operator bool();
        if (!is("bool N::S::operator bool() const"))
            return 4;
        (void)a.operator int();
        if (!is("int N::S::operator int()"))
            return 5;
        (void)a.operator char();
        if (!is("virtual char N::S::operator char()"))
            return 6;
        (void)static_cast<volatile N::S &>(a).operator const N::B *();
        if (!is("const B *N::S::operator const N::B *() volatile"))
            return 7;
    }
    if (!is("virtual N::S::~S()"))
        return 8;
    N::C<int> c(1);
    if (!is("N::C<int>::C(T) [T = int]"))
        return 9;
    N::C<int> d(1, 2.0);
    if (!is("N::C<int>::C(T, U) [T = int, U = double]"))
        return 10;
    (void)c.operator int();
    if (!is("T N::C<int>::operator int() const [T = int]"))
        return 11;
    char *p = c;
    if (p || !is("U *N::C<int>::operator char *() [T = int, U = char]"))
        return 12;
    N::O o;
    if (!is("N::O::O()"))
        return 13;
    (void)o.operator long();
    if (!is("long N::O::operator long() const"))
        return 14;
    return 0;
}
