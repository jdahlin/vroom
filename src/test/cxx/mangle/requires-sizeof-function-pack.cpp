/* [abi:expressions] sZ <function-param>: sizeof... of a function parameter
   pack, here one of an abbreviated function template */
// MANGLE: _Z1fIJilEEiDpT_QgtsZfp_Li1E
int f(auto... x) requires(sizeof...(x) > 1) { return 0; }
// MANGLE: _Z1gIJilEEiiDpT_QgtsZfp0_Li1E
template <class... A> int g(int, A... x) requires(sizeof...(x) > 1) { return 0; }
int call = f(1, 2L) + g(0, 1, 2L);
