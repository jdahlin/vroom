/* cxx-run-flags: -std=c++20 -w -fno-sema2 */
// [ext:pretty_function] lambdas and local classes in member templates.
static const char *const expected[] = {
    "auto B::H::f(int *, const int &)::(lambda)::operator()() const",
    "auto B::H::f(int *, const int &)::(lambda)::operator()() const",
    "auto B::H::f(int *, const int &)::(lambda)::operator()(auto) const [x:auto = int]",
    "auto B::H::f(int *, const int &)::(lambda)::operator()(const D &, D *) const",
    "void B::H::f(int *, const int &)::L::m()",
    "int B::H::f(int *, const int &)::L::n()",
    "void B::H::f(int *, const D &) [D = int]",
    "auto B::H::s(int)::(lambda)::operator()() const",
    "auto C<int>::g(char)::(lambda)::operator()() const [T = int]",
    "auto C<int>::g(char)::(lambda)::operator()(auto) const [T = int, x:auto = int]",
    "auto C<int>::g(char)::(lambda)::operator()()::(lambda)::operator()(T) const [T = int]",
};
static unsigned at, failed;
static void check(const char *name)
{
    if (at >= sizeof expected / sizeof *expected ||
        __builtin_strcmp(name, expected[at]))
        failed = 1;
    at++;
}
#define P check(__PRETTY_FUNCTION__)
struct B{ struct H{ template<class D> void f(int*,const D&); template<class D> static int s(D d) { auto l=[&]()->D{P; return d;}; return l(); } }; };
template<class D> void B::H::f(int*q,const D&d){ auto t=[&]()->bool{P; return true;}; t(); auto u=[&](){P;}; u(); auto v=[&](auto x)->bool{P; return true;}; v(1); auto w=[&](const D&x, D*y)->D{P; return x;}; w(d,0); struct L{ void m(){P;} int n(){P;return 1;}}; L().m(); L().n(); P;}
template<class T> struct C{ template<class K> void g(K k){ auto t=[&]()->bool{P; return true;}; t(); auto v=[&](auto x)->K{P; return k;}; v(1); auto z=[&]{ auto y=[&](T)->K*{P; return 0;}; y(1);}; z(); } };
int main()
{
    B::H h; h.f(0,1); B::H::s(1); C<int>().g('c');
    return failed || at != sizeof expected / sizeof *expected;
}
