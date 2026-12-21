/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [abi:mangling.expression]: a dependent template argument the mangler
   has no production for yet is refused where the function template is
   declared, not met while lowering */
template <int N> struct A {};
template <class T> int f(A<sizeof(T)>) { return 1; }
