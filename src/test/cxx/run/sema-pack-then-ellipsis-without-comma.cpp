/* cxx-run-flags: -std=c++20 */
/* [dcl.fct]/3, /22: in R(A......) the first ellipsis is the pack's, the
   second the function's (libstdc++ 13's _Mem_fn_traits and
   _Weak_result_type_impl specialize for both R(A...) and R(A......)) */
template <class T> struct Kind { static constexpr int value = 0; };
template <class R, class... A> struct Kind<R(A...)> {
    static constexpr int value = 1;
};
template <class R, class... A> struct Kind<R(A......)> {
    static constexpr int value = 2;
};
template <class R, class C, class... A> struct Kind<R (C::*)(A...) const> {
    static constexpr int value = 3;
};
template <class R, class C, class... A> struct Kind<R (C::*)(A......) const> {
    static constexpr int value = 4;
};
struct S;
static_assert(Kind<int(char)>::value == 1);
static_assert(Kind<int()>::value == 1);
static_assert(Kind<int(char, ...)>::value == 2);
static_assert(Kind<int(...)>::value == 2);
static_assert(Kind<int (S::*)(char) const>::value == 3);
static_assert(Kind<int (S::*)(char, ...) const>::value == 4);
template <class... A> int count(A......) { return sizeof...(A); }
int several(auto......) { return 7; }
int main() { return count(1, 'a') != 2 || several(1, 2) != 7; }
