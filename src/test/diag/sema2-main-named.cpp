/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only -pedantic-errors */
/* [basic.start.main]/3 */
int main() { return 0; }
int again() { return main(); }
using Type = decltype(main);
int (*pointer)() = &main;
namespace n { int main(); int own() { return main(); } }
