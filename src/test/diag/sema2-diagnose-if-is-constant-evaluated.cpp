/* diag-mode: -c */ /* diag-vxx-flags: -std=c++20 -fsema2 */
// [ext:clang_diagnose_if]: its condition is not manifestly constant-evaluated,
// an enable_if's is
constexpr bool ice() { return __builtin_is_constant_evaluated(); }
int g(int n) __attribute__((enable_if(ice(), "")));
int k(int n) __attribute__((diagnose_if(ice(), "D", "warning")));
int k2(int n) __attribute__((diagnose_if(!ice(), "D2", "warning")));
int k3(int n) __attribute__((diagnose_if(__builtin_is_constant_evaluated(), "D3", "warning")));
int k4(int n) __attribute__((diagnose_if(!__builtin_is_constant_evaluated(), "D4", "warning")));
int h(int n) { return g(n); }
int i(int n) { return k(n) + k2(n) + k3(n) + k4(n); }
