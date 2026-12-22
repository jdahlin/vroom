/* diag-vxx-flags: -std=c++20 -fsema2 */
/* every attribute whose arguments the parser passes over is reported
   (doc/PLAN-sema2-recovery.md) */
constexpr int n = 1;
[[clang::annotate("a", n)]] int first;
[[clang::annotate("b", n)]] int second;
