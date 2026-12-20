/* diag-vxx-flags: -std=c++20 -fsema2 */
/* simple-declarations sema2 has no rule for yet */
int x{1};
int y(1);
long z;
int f() = delete;
[[maybe_unused]] int w;
auto [p, q] = 0;
