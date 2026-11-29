// [abi:expressions] srN <unresolved-type> <level>+ E <name>: T::A::value in a
// non-type template parameter's type (cppgc visitor.h:483).
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
struct Yes { struct S { static constexpr bool value = true; }; using A = S; };
struct No { struct S { static constexpr bool value = false; }; using A = S; };
template <class X, typename enable_if<X::S::value>::type * = nullptr> int f(const X &) { return 1; }
template <class X, typename enable_if<!X::S::value>::type * = nullptr> int f(const X &) { return 2; }
template <class X, typename enable_if<X::A::value>::type * = nullptr> int g(const X &) { return 3; }
int main() { if (f(Yes()) != 1 || f(No()) != 2 || g(Yes()) != 3) return 1; return 0; }
