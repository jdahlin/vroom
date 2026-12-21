/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.access.base]/4, /5: access along the inheritance path, in
   context: a private base's members and the conversion to it inside the
   derived class, through a friend of an intermediate base (the
   standard's example), protected members from a derived class
   ([class.protected]/1); [over.best.ics]: a conversion to an inaccessible
   base is ranked like any other, judged only once chosen (an exact match
   wins in either order) */
struct B { int m = 3; int get() const { return m; } };
struct S : private B {
    friend struct N;
    int own() { return m + get(); }
};
struct N : private S {
    int f()
    {
        B *p = this;
        return p->m;
    }
};
struct P {
  protected:
    int y = 5;
    int twice() const { return 2 * y; }
};
struct Q : P {
    int get() { return y + this->twice(); }
};
struct E : protected P {};
struct F : E {
    int h() { return y; }
};
struct Base {};
struct Derived : private Base {
    int in();
};
int pick(Base *) { return 1; }
int pick(Derived *) { return 2; }
int other(Derived *) { return 4; }
int other(Base *) { return 3; }
int Derived::in()
{
    Base *b = this;
    return pick(b) + pick(this);
}
int main()
{
    S s;
    N n;
    Q q;
    F f;
    Derived d;
    int result = 0;
    result += (s.own() != 6);
    result += 2 * (n.f() != 3);
    result += 4 * (q.get() != 15);
    result += 8 * (f.h() != 5);
    result += 16 * (pick(&d) != 2);
    result += 32 * (other(&d) != 4);
    result += 64 * (d.in() != 3);
    return result;
}
