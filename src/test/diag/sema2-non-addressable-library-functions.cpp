/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [namespace.std]/6: the address of std::move and its siblings, which clang
   refuses from C++20; not of the algorithm of that name, and not a call */
namespace std { inline namespace v1 {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> constexpr typename remove_reference<T>::type &&move(T &&t) { return static_cast<typename remove_reference<T>::type &&>(t); }
template <class I, class O> O move(I, I, O);
template <class T> constexpr T *addressof(T &t) { return &t; }
int addressof(int, int);
} }
struct B {}; struct D : B {};
int *(*alg)(int *, int *, int *) = std::move;
int (*two)(int, int) = &std::addressof;
template <class F> void take(F);
void f() { take(std::move<B &>); take(&std::addressof<B>); B b; (std::move)(b); (*std::move<B &>)(b); (void)&std::move<B &>; }
template <class T> void g(T t) { take(&std::move<T &>); }
template void g(B);
template <B &&(*P)(B &)> struct X {}; X<std::move<B &>> x;
template <class T> concept C = requires { &std::move<T>; }; static_assert(!C<B &>);
bool eq = std::move<B &> == nullptr;
void h() { std::move<B &>; auto &r = std::move<B &>; auto l = [](auto f) {}; l(std::move<B &>); }
void calls(B b) { (void)std::move<B &>(b); (void)(std::move)(b); (void)std::addressof<B>(b); }
