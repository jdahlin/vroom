/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.constexpr]/1: a constexpr variable template is a definition */
template<typename T> extern constexpr T vc;
template<typename T> extern constexpr T vd = 1;
struct S { template <class T> static constexpr T m; static constexpr int k; };
template <class T> constexpr T u;
