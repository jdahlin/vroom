/* diag-vxx-flags: -std=c++23 */
/* [impl.clang]: the first use of a class template specialization whose static_assert fails says no more, later ones that its constructors are missing; types as written in a template; a member's type after an attribute */
namespace m10 {
template <class E> inline constexpr bool ok = false;
struct tag {}; struct sp {};
template <class T, class E> struct ex { static_assert(ok<E>, "bad E"); explicit ex(tag, T &); ex(sp &); ex(int); };
template <class T, class G> auto tr(bool b, T &t) { if (b) return ex<T, G>(tag(), t); if (!b) return ex<T, G>(tag{}, t); return ex<T, G>(1); }
template <class S, class G, class... A> auto f(S &s, A &&...a) { using P = G; return ex<S, P>(s, static_cast<A &&>(a)...); }
template <class S, class G> auto br(S &s) { return ex<S, G>{s}; }
template <class S, class G> void loc(S &s) { ex<S, G> a(s); ex<S, G> b = s; ex<S, G> c; }
void g() { int i = 0; sp s; tr<int, int>(true, i); f<sp, long>(s); f<sp, long>(s, 1); f<sp, long>(s); br<sp, long>(s); loc<sp, long>(s); }
ex<int, char> v1(3); ex<int, char> v2(3); ex<int, char> v3; void h(ex<int, char>); void k() { h(4); (void)ex<int, char>(5); (void)static_cast<ex<int, char>>(5); }
}
namespace m12 {
template <class E> inline constexpr bool ok = false;
struct tag {}; struct un {}; int &ref(int &); un unx(int &);
#define X(N, B, P, S, C) namespace N { template <class T, class E> class ex B { P static_assert(S, "bad"); public: C explicit ex(tag, T &); template <class F, class... A> explicit ex(tag, F &&, A &&...); }; \
template <class T> struct o { T v; template <class F> auto tr(F &&f) & { using G = decltype(f(v)); static_assert(ok<G>, "result"); if (v) { return ex<T, G>(); } return ex<T, G>(tag{}, static_cast<F &&>(f), v); } }; void g() { o<int> x{}; x.tr(ref); x.tr(unx); } }
template <class T> struct base { };
X(a, , , ok<E>, ex();)
X(b, : base<T>, , ok<E>, ex();)
X(c, , using t = T;, ok<E>, ex();)
X(d, , int m; , ok<E>, ex();)
X(e, , , ok<E>, )
X(f, , , ok<E>, ex() noexcept(sizeof(T) > 1) requires (sizeof(T) > 1);)
}
namespace m13 {
template <class E> inline constexpr bool ok = false; struct sp {};
template <class S, class P, class... A> class op { static_assert(ok<S>, "bad"); public: explicit op(S &, A...); private: S &s; P p = P(); };
template <class P = void, class S, class... A> [[nodiscard]] auto f(S &s, A &&...a) { using Q = int *; return op<S, Q, A &&...>(s, static_cast<A &&>(a)...); }
template <class P = void, class S> auto g(S &s) { return op<S, int *>(s); }
template <class P = void, class S> void h(S &s) { (void)op<S, int *>(s); }
void t() { sp s; f(s); f<int *>(s); g<char>(s); h<char>(s); }
}
namespace m15 {
template <class E> inline constexpr bool ok = false; struct sp {};
template <class S> class op { static_assert(ok<S>, "bad"); public: explicit op(S &); private: S &s; };
template <class S> void h(S &s) { (void)op<S>(s); }
template <class S> void h2(S &s) { op<S> a(s); }
template <class S> void h3(S &s) { op<S> a = op<S>(s); }
void t() { sp s; (void)op<sp>(s); (void)op<sp>(s); h(s); h2(s); h3(s); }
}
namespace m16 {
template <class T> struct nc { nc(); explicit nc(T *); }; template <class T> struct dl { using e = T; }; 
template <class T> struct ac { using h = nc<T>; using e = T; };
template <class T, class A = dl<T>> class ms { static_assert(sizeof(T) == 4, "x"); public: using at = A; using hh = typename at::h; ms(); 
 template <class T2, class A2> constexpr ms(const ms<T2, A2> &o) : p(o.p), r(o.r) { static_assert(__is_constructible(hh, const typename A2::h &), "handle"); }
 private: [[no_unique_address]] hh p{}; int r; template <class, class> friend class ms; };
void a() { ms<int, ac<int>> m; [[maybe_unused]] ms<const int, ac<const int>> n(m); }
}
