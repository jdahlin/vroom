/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [basic.lookup.qual] qualified names: N::x in expressions and
   calls ([namespace.qual], overloads among them), ::x, nested and inline
   namespaces, N::T as a type, and out-of-line definitions of namespace
   members ([dcl.meaning]/1, [namespace.memdef]/2), whose parameters and
   body look names up in the namespace */
int g = 1;
namespace N {
typedef long T;
extern int v;
int f(int);
long f(long);
int twice(int);
namespace J {
extern T u;
int g = 20;
}
inline namespace I {
int w = 300;
}
}
int N::v = 4000;
N::T N::J::u = 50000;
int N::f(int a) { return a + v; }
long N::f(long a) { return a + 2; }
int N::twice(int a) { return f(a) + J::g + g; }
namespace N {
namespace J {
int h() { return g + ::g + N::v; }
}
}
/* [namespace.def]/7: an inline namespace's members, nested ones too, found
   by unqualified lookup in the enclosing namespace */
namespace K {
inline namespace V {
const int a = 6;
inline namespace X {
const int deep = 7;
}
}
int b = a + deep;
}
int differs(long got, long want) { return got != want; }
int main()
{
    N::T t = N::f(3L);
    return differs(N::v, 4000) + differs(N::J::u, 50000) + differs(t, 5) +
           differs(N::f(1), 4001) + differs(N::twice(2), 4002 + 20 + 1) +
           differs(N::w, 300) + differs(N::I::w, 300) + differs(::g, 1) +
           differs(N::J::h(), 20 + 1 + 4000) + differs(K::b, 13) +
           differs(K::deep, 7);
}
