/* diag-vxx-flags: -std=c++23 -Wall */
/* [impl.clang]: a base whose static_assert fails is none, and an object of such a class is not destroyed; nodiscard of a lambda; nonnull of any declaration, as libc++'s .verify.cpp tests need them */
namespace n2 {
struct X { private: ~X() {} };
template <class T> struct D { union { char n; T v; }; bool e; constexpr ~D() { if (e) v.~T(); } constexpr D() noexcept : n(), e(false) {} };
template <class T> struct O : D<T> { static_assert(__is_destructible(T), "non-destructible"); constexpr O() noexcept {} };
int run() { { O<X> a; } }
}
namespace n3 {
struct ios_base { virtual ~ios_base(); };
template <class C, class T> struct bi : public ios_base { static_assert(sizeof(C) == sizeof(T), "same"); ~bi() override; };
template <class C, class T> struct ot : virtual public bi<C, T> { ~ot() override; };
struct u : public ot<char, int> {};
template <class C, class T> struct ou : virtual public bi<C, T> { typedef C ct; explicit ou(C *c) { this->init(c); } ~ou() override; ou(const ou &) = delete; };
struct v : public ou<char, int> {};
}
namespace n5 {
template <class T> concept I = sizeof(T) == 4;
inline constexpr auto indices = [] [[nodiscard]] (I auto n) static { return n; };
inline constexpr auto i2 = [] [[nodiscard]] (int n) static { return n; };
inline constexpr auto i3 = [] [[nodiscard]] (auto n) { return n; };
void f() { indices(5); i2(3); i3(4); }
}
namespace n6 {
template <class C> struct S { int compare(const C *__attribute__((nonnull)) p) const; };
template <class C> bool operator==(const S<C> &a, const C *__attribute__((nonnull)) b) { return !a.compare(b); }
template <class C> bool operator<(const S<C> &a, const C *_Nonnull b);
struct R { bool operator>(const char *__attribute__((nonnull)) b) const; };
void f(S<char> s, R r) { (void)(s == (const char *)0); (void)(s < (const char *)0); (void)(r > nullptr); }
}
namespace n8 {
template <class C> struct S; template <class C> bool operator==(const S<C> &a, const C *b);
template <class C> struct S { template <class D> friend bool operator==(const S<D> &, const D *); };
template <class C> bool operator==(const S<C> &a, const C *__attribute__((nonnull)) b) { return *b; }
template <class C> bool h(const C *b); template <class C> bool h(const C *__attribute__((nonnull)) b) { return *b; }
bool k(const char *b); bool k(const char *__attribute__((nonnull)) b) { return *b; }
void f(S<char> s) { const char *const np = nullptr; (void)(s == np); h<char>(np); k(np); }
}
