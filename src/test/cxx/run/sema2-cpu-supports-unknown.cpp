/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* sema2: [impl.clang]: a feature __builtin_cpu_supports does not know is
   only warned of, and no CPU has it */
extern "C" int printf(const char *, ...);
int main()
{
    __builtin_cpu_init();
    printf("%d\n", __builtin_cpu_supports("no-such-cpu"));
}
