/* diag-vxx-flags: -std=c++20 -fsema2 --target=x86_64-w64-mingw32 */
/* diag-mode: -c */
/* sema2: [ext:clang_builtin_functions]: the thread pointer is Linux's */
void *p()
{
    return __builtin_thread_pointer();
}
