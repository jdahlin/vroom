/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a constexpr call is refused until its body is evaluated */
constexpr int id(int n) { int copy = n; return copy; }
constexpr int size = id(3);
