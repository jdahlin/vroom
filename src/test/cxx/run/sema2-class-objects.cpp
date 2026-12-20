/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-class-objects-c.c */
/* sema2: objects of class type without bases or member functions:
   [class.copy.ctor]/14 copies, [class.copy.assign]/12 assignments, the
   built-in & of [over.match.oper]/12, argument-dependent lookup of a call
   with an argument of class type ([basic.lookup.argdep]/2), and objects
   passed and returned by value ([abi:calls]: in registers, integer and
   floating, in memory, an empty class, a union).  The C unit, built by the
   C front end, makes and reads the objects: the two front ends agree on
   the ABI; failures() counts the values that differ */
struct P { int x; int y; };
struct Big { long a; long b; long c; };
struct M { double d; int i; };
struct F { float a; float b; float c; };
struct E {};
union U { int i; float f; };
extern "C" P make_p(int x, int y);
extern "C" Big make_big(long a, long b, long c);
extern "C" M make_m(double d, int i);
extern "C" F make_f(float a, float b, float c);
extern "C" int read_p(P p);
extern "C" long read_big(Big b);
extern "C" int read_m(M m);
extern "C" int read_f(F f);
extern "C" int read_u(U u);
extern "C" U make_u(int i);
extern "C" int read_global(P *p);
extern "C" void expect(long got, long want);
extern "C" int failures();
P g;
namespace N {
struct T { int i; };
int pick(T t) { (void)t; return 7; }
int through(T *t) { (void)t; return 8; }
inline namespace V {
struct W { char c; };
}
int versioned(V::W w) { (void)w; return 9; }
}
N::T t;
N::W w;
P copy(P p) { return p; }
Big pass(Big b) { Big c = b; return c; }
M mixed(M m) { M n = m; return n; }
F floats(F f) { return f; }
E empty(E e) { return e; }
int main()
{
    P a = make_p(3, 4);
    P b = a;
    P c = copy(b);
    expect(read_p(c), 34);
    Big d = pass(make_big(1, 2, 3));
    expect(read_big(d), 123);
    M m = mixed(make_m(2.5, 7));
    expect(read_m(m), 257);
    F f = floats(make_f(1, 2, 3));
    expect(read_f(f), 123);
    E e;
    E e2 = empty(e);
    expect(sizeof e2, 1);
    U u = make_u(5);
    expect(read_u(u), 5);
    expect(read_global(&g), 0);
    g = c;
    expect(read_global(&g), 7);
    expect(pick(t), 7);
    expect(through(&t), 8);
    expect(versioned(w), 9);
    return failures();
}
