/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.inst]/2: a class template specialization named where a
   complete type is not needed (a pointer) is declared alone, so an
   explicit specialization may still follow ([temp.expl.spec]/7) and the
   earlier pointer names it; it is instantiated where a complete type is
   needed: an object, a by-value parameter and return, a pointer
   conversion's derived-to-base test ([over.ics.rank]/4.3; /4.4.1 of
   plain classes) */
template <class T> struct A {
    T a;
};
A<int> *early;
template <> struct A<int> {
    int x, y;
};

struct Base {
    int v;
};
template <class T> struct D : Base {
    T w;
};
struct M : Base {};
struct N : M {};
template <class T> struct W {
    T v;
};

W<int> make(int x);
int take(W<long> w) { return static_cast<int>(w.v); }
W<int> make(int x)
{
    W<int> w;
    w.v = x;
    return w;
}
int f(Base *) { return 1; }
int f(void *) { return 2; }
int g(Base *) { return 1; }
int g(M *) { return 2; }
D<int> *pd;
N *pn;

int main()
{
    int wrong = 0;
    A<int> a{1, 2};
    early = &a;
    wrong += early->y != 2;
    wrong += sizeof(A<int>) != 2 * sizeof(int);
    wrong += make(4).v != 4;
    wrong += take(W<long>{5}) != 5;
    D<int> d;
    d.v = 3;
    wrong += d.v != 3;
    wrong += f(pd) != 1;
    wrong += g(pn) != 2;
    return wrong;
}
