/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.def.default] a default constructor and a destructor
   defaulted in their class: not user-provided, so trivial or not as the
   implicit ones ([class.default.ctor]/3, [class.dtor]/8), and defined as
   they are, running the subobjects' constructors and destructors */
int events;
struct Counted {
    Counted() { events = events * 10 + 1; }
    ~Counted() { events = events * 10 + 2; }
};
struct Trivial {
    Trivial() = default;
    ~Trivial() = default;
    int x;
};
struct Holder {
    Holder() = default;
    ~Holder() = default;
    Counted c;
    int y = 7;
};
struct Derived : Counted {
    Derived() = default;
    Derived(int) {}
};
static_assert(__is_trivially_destructible(Trivial));
static_assert(!__is_trivially_destructible(Holder));
static_assert(!__is_aggregate(Trivial));
int run()
{
    Trivial t;
    t.x = 1;
    Holder h;
    Derived d;
    return h.y + t.x;
}
int main()
{
    int r = run();
    /* Holder's Counted, Derived's base, then both destroyed */
    return r - 8 + events - 1122;
}
