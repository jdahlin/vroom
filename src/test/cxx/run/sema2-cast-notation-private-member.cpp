/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.cast]/4: the cast notation converts pointers to members both ways
   across an inaccessible base */
/* cxx-run-requires: os!=windows */
struct Base {
    int first;
    int second;
};
struct Other {
    int other;
};
struct Derived : private Other, private Base {
    Derived() : Other{1}, Base{2, 3} {}
    static int Base::*second_of_base() { return &Base::second; }
    int read(int Base::*p) const { return static_cast<const Base &>(*this).*p; }
};
struct Open : Base, Other {};

int main()
{
    Derived d;
    int Derived::*down = (int Derived::*)Derived::second_of_base();
    typedef int Base::*InBase;
    int Base::*up = InBase(down);
    Open o;
    o.second = 7;
    int Open::*direct = (int Open::*)&Base::second;
    return d.*down == 3 && d.read(up) == 3 && o.*direct == 7 ? 0 : 1;
}
