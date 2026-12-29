/* diag-vxx-flags: -std=c++23 -Wall */
/* what libc++'s .verify.cpp tests found: which declaration's attributes a class has, errors that follow from one already given, and casts, bases and types as they are written */
struct [[deprecated]] d0 {}; d0 *p1;
struct [[deprecated]] f0; f0 *p2;
struct [[deprecated]] g; struct g {}; g *p3;
template <class T> struct [[deprecated]] h {}; h<int> p4;
template <class T> struct [[deprecated]] i; template <class T> struct i {}; i<int> p5;
template <class T> struct [[deprecated]] j; template <class T> struct j<T *> {}; j<int *> p6;
template <class T> struct [[deprecated]] k; template <> struct k<int> {}; k<int> p7;
template <class T> struct [[deprecated]] k2 {}; template <> struct k2<int> {}; k2<int> p8;
template <class T> [[deprecated]] void f(T) {} template <> void f(int) {} void g() { f(1); f(1.0); }
template <class T> [[nodiscard]] int n(T) { return 1; } template <> int n(int) { return 1; } void h1() { n(1); n(1.0); }
template <class T> [[deprecated]] int v = 1; template <> int v<int> = 2; int z = v<int> + v<long>;
template <class T> struct [[nodiscard]] r {}; template <> struct r<int> {}; r<int> a(); r<long> b(); void i1() { a(); b(); }
template <class T> struct s { [[deprecated]] void m(); }; template <> void s<int>::m() {} void j1(s<int> x, s<long> y) { x.m(); y.m(); }
typedef decltype(sizeof 0) size_t;
template <class T, class... A> struct chk { static constexpr size_t value = sizeof...(A) - 1; };
template <class T> struct chk<T> { static_assert(sizeof(T) == 0, "type not in empty type list"); };
template <class T, class... A> struct one_of : public chk<T, A...> {};
template <class... T> struct tup {};
template <size_t I, class... T> struct el; template <size_t I, class... T> struct el<I, tup<T...>> { using type = __type_pack_element<I, T...>; };
template <size_t I, class... T> typename el<I, tup<T...>>::type &get_of(tup<T...> &);
template <class T, class... A> constexpr T &get_of(tup<A...> &t) noexcept { return get_of<one_of<T, A...>::value>(t); }
void f1() { tup<> t; get_of<char *>(t); tup<int> i; get_of<int>(i); }
