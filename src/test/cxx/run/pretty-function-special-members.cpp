/* cxx-run-flags: -std=c++20 -w -fno-sema2 */
// [ext:pretty_function] conversion functions, constructors, operators and
// namespace members around a lambda.
static const char *const expected[] = {
    "auto ns::in(W<int>, const W<int> &, W<int *>, const int)::(lambda)::operator()() const",
    "auto Arr<int, 2>::m(int (&)[2], const Arr<int, 2> &)::(lambda)::operator()() const [T = int, N = 2]",
    "auto tr(int)::(lambda)::operator()() const",
    "auto S<int>::S()::(lambda)::operator()() const [T = int]",
    "auto S<int>::operator int()::(lambda)::operator()() const [T = int]",
    "auto S<int>::S(char)::(lambda)::operator()() const [T = int]",
    "auto S<int>::S()::(lambda)::operator()() const [T = int]",
    "auto S<int>::operator+(int)::(lambda)::operator()() const [T = int]",
    "auto V<long>::z(int)::(lambda)::operator()() const",
    "auto plain()::(lambda)::operator()(int)::(lambda)::operator()() const",
    "void plain()::(lambda)::operator()(int)::L::m()",
    "auto plain()::(lambda)::operator()(int, char)::(lambda)::operator()() const",
    "auto plain()::(lambda)::operator()(const int &, int)::(lambda)::operator()() const",
    "auto two()::(lambda)::operator()(int)::(lambda)::operator()() const",
    "auto ptr(V<int *>, int *const *, int *)::(lambda)::operator()() const",
    "auto lib(V<D>)::(lambda)::operator()() const",
    "auto lib(ns::W<(anonymous namespace)::An>)::(lambda)::operator()() const",
    "auto call(const (anonymous namespace)::An &)::(lambda)::operator()() const",
    "auto lib(std::nullptr_t)::(lambda)::operator()() const",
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
template<class T> struct V{ };
namespace ns{ template<class T> struct W{}; template<class T> void in(W<T>, const W<T>&, W<T*>, const T){ [&]{P;}(); } }
template<class T,int N> struct Arr{ void m(T(&a)[N], const Arr&){ [&]{P;}(); } };
template<class T> auto tr(T t)->V<T>{ [&]{P;}(); return {}; }
template<class T> struct S{ operator T(){ [&]{P;}(); return T(); } template<class U> S(U u){ [&]{P;}(); } S(){ [&]{P;}(); } T operator+(T){[&]{P;}(); return T();} template<class U> static U s(U&&...){return 0;} };
template<> struct V<long>{ template<class T> void z(T){[&]{P;}();} };
void plain(){ [&](auto a){ [&]{P;}(); struct L{void m(){P;}}; L().m(); }(1); [&](auto...a){ [&]{P;}(); }(1,'c'); [&](const auto&a,int b)->int{ [&]{P;}(); return 1;}(1,2); }
template<class T> void two(){ [&](auto a){ [&]{P;}(); }(1); }
template<class T> void ptr(V<T> v, const T* c, T d){ [&]{P;}(); }
template<class T> void lib(T){ [&]{P;}(); }
template<class F> void call(const F&f){ [&]{P;}(); }
struct D{}; namespace{struct An{};}
int main()
{
    ns::in<int>({}, {}, {}, 1); int a[2]; Arr<int,2>().m(a,{}); tr(1); (void)(int)S<int>(); S<int>('c'); S<int>()+1; V<long>().z(1); plain(); two<int>(); ptr<int*>({},0,0); lib(V<D>()); lib(ns::W<An>());  call(An());  lib(nullptr);
    return failed || at != sizeof expected / sizeof *expected;
}
