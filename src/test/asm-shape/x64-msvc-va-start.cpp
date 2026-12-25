/* [impl.clang]: __va_start, which vadefs.h declares and its va_start calls, is
 * the builtin: the register arguments are saved, and nothing is called.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: "?second@@YAHHZZ": \tmovq\t%rdx, \d+\(%rbp\)\n
 * NO-MATCH: "?second@@YAHHZZ": __va_start
 */
extern "C" void __va_start(char **, ...);

int second(int first, ...)
{
    char *list;
    __va_start(&list, &first, sizeof first, alignof(int), &first);
    return *reinterpret_cast<int *>(list);
}
