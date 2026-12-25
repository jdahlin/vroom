/* cxx-run-flags: -std=c++20 -fsema2 */
// [namespace.udecl]/19: an inherited constructor's access is that of the base's where it is called, a friend here,
// and is not checked again for the constructor it makes (WebKit's PrimitiveNumeric)
extern "C" int printf(const char *, ...);
struct Empty {};
template <class T> struct Traits { static T empty() { return T(Empty()); } };
template <class C> struct Number {
    int v; Number(int i) : v(i) {}
private:
    template <class> friend struct Traits;
    Number(Empty) : v(-1) {}
};
template <class R> struct Length : Number<R> { using Base = Number<R>; using Base::Base; };
int main() { printf("%d %d\n", Traits<Length<int>>::empty().v, Length<int>(4).v); }
