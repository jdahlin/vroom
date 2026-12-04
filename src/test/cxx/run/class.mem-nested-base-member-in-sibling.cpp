// [class.mem]/6, [class.member.lookup]: a nested class derived from another
// nested class names the base's members in its declarations, when a member
// function of the enclosing class names the derived one (the parser's
// first pass of the enclosing class keeps the base's members only in its
// snapshot; llvm-strings' CharSet::MultiByteStateless : Base<UTF32>)
struct C {
    struct B {
        using T = int;
    };
    struct M : B {
        static T r(T x) { return x + 1; }
    };
    template <typename U> struct Base {
        using CharT = U;
    };
    struct N : Base<unsigned> {
        bool read(CharT &ch) const
        {
            ch = 7;
            return true;
        }
    };
    struct S : Base<char> {
        static bool is(CharT c)
        {
            N n;
            N::CharT u = 0;
            return n.read(u) && u == 7 && c == 1;
        }
    };
    static int f() { return M::r(41); }
};

int main()
{
    if (C::f() != 42)
        return 1;
    if (!C::S::is(1))
        return 2;
    return 0;
}
