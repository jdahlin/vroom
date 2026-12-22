/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [ext:gnu_library_builtins] a function with C language linkage is an
   instruction of the x86 headers by clang's whole signature: one of another
   return or parameter type is the program's own */
extern "C" int _mm_pause() { return 5; }
extern "C" int _mm_getcsr(int x) { return x + 1; }
extern "C" void _mm_clflush(char *p) { *p = 7; }

int main()
{
    char c = 0;
    _mm_clflush(&c);
    return _mm_pause() == 5 && _mm_getcsr(1) == 2 && c == 7 ? 0 : 1;
}
