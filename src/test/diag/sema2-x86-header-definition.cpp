/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a builtin of clang's x86 headers is not the program's to define */
extern "C" void _mm_pause() {}
extern "C" unsigned _mm_getcsr();
unsigned _mm_getcsr() { return 0; }
/* (the headers define some of them static) */
extern "C" {
static unsigned long long __rdtsc() { return 0; }
}
