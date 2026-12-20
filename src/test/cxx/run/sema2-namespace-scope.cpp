/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: the symbols of namespace-scope variables (data and bss) and
   functions ([abi:mangling-structure]: a function is mangled, a variable of
   the global namespace and main are not) */
int initialized = 7;
int zeroed;
int f();
int f()
{
    return 3;
}
int main()
{
    return 0;
}
