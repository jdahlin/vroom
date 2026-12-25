/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.funcs]/4: the implicit object parameter of a base class's
// member refers to the base, so binding a derived object to it is a
// derived-to-base conversion ([over.ics.ref]/1), ranked against the other
// arguments; one a using-declaration brings in is the derived class's
struct O {
    int operator<<(const void *) { return 1; }
    int near(long) { return 1; }
};
int operator<<(O &, const char *) { return 2; }
struct SS : O {};
struct Deeper : SS {};
struct Member {
    int operator+(int) { return 1; }
};
int operator+(Member &, int) { return 2; }
struct Used : Member {
    using Member::operator+;
};
struct Below : Used {};
/* [over.match.best]/1: a static member's object argument ranks against
   nothing */
struct Values {
    static int of(unsigned char) { return 1; }
    int of(char) const { return 2; }
};
struct Inherits : Values {
    int go() { return of('a') * 10 + of(static_cast<unsigned char>('a')); }
};
struct Base {
    int f(long) { return 1; }
};
struct Middle : Base {
    using Base::f;
    int f(char) { return 2; }
};
struct Top : Middle {};
int pick(Base &) { return 1; }
int pick(Middle &) { return 2; }
int main()
{
    SS s;
    Deeper d;
    if ((s << "x") != 2 || (d << "x") != 2)
        return 1;
    Top t;
    if (t.f(1L) != 1 || t.f('a') != 2 || pick(t) != 2)
        return 2;
    Used u;
    Below below;
    if (u + 1 != 1 || below + 1 != 1)
        return 4;
    if (Inherits().go() != 21)
        return 5;
    O o;
    if ((o << "x") != 2 || s.near(1) != 1)
        return 3;
    return 0;
}
