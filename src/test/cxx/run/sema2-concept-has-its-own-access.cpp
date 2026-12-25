/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.access]/1, [temp.constr.atomic]/3: a concept asked for in a member or a
   friend uses no private name of the class, and is not satisfied there and
   refuted elsewhere; [impl.clang]: of a class being defined it finds the
   members declared so far */
template <bool B> struct bc { static constexpr bool v = B; };
#define S(...) static_assert(__VA_ARGS__)
namespace kept
{
template<class T>concept Hx=requires(T t){t.x;};
class R{int x;public:static constexpr int g(){return Hx<R>;} template<class T>struct I{static constexpr bool v=Hx<R>;static constexpr bool w=Hx<T>;};};
S(!R::g());
S(!Hx<R>);
S(!R::I<R>::v);
S(!R::I<R>::w);
}
namespace members
{
template <class T> concept Foo = requires(T t) { t.foo(); };
template <class T> concept Deep = Foo<T> && requires(T t){ requires Foo<T>; };
struct A{void foo();static constexpr bool b=Foo<A>; static constexpr bool d=Deep<A>;};
S(A::b);S(A::d);
template<class T> struct Q{void foo();static constexpr bool b=Deep<Q>; void h()requires Foo<Q>;};
S(Q<int>::b);S(requires(Q<int> q){q.h();});
template <class T> concept Priv = requires(T t) { t.p(); };
template <class T> concept Made = requires { T(1); };
template <class T> concept Dies = requires(T*t) { t->~T(); };
template <class T> concept Nested = requires { typename T::N; };
template <class T> concept Lam = requires(T t) { [](auto &x){return x.p();}(t); };
class B{void p();B(int);~B();struct N{};public:
 static constexpr bool f(){return Priv<B>||Made<B>||Dies<B>||Nested<B>;}
 struct I{static constexpr bool f(){return Priv<B>;}};
 template<class T>static constexpr bool g(){return Priv<T>||Priv<B>;}
 friend constexpr bool h(){return Priv<B>;} friend constexpr bool i(B*){return Priv<B>;}
 static constexpr bool own(){return requires(B&b){b.p();typename B::N;};}
};
S(!B::f());S(!B::I::f());S(!B::g<B>());S(!i((B*)0));S(B::own());S(!Priv<B>);
}
int main() {}
