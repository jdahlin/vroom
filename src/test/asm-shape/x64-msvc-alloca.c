/* clang: with Microsoft's extensions, the target's default, _alloca is __builtin_alloca, whether <malloc.h>
 * declares it or nothing does, and under -fno-builtin: no library has the function.  The space is taken page
 * by page, by ___chkstk_ms.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -fno-builtin
 * MATCH: declared: \tcallq\t___chkstk_ms\n(?:.*\n)*?\tcallq\ttaken\n
 * MATCH: undeclared: \tcallq\t___chkstk_ms\n(?:.*\n)*?\tcallq\ttaken\n
 */
void taken(void *);
void undeclared(int n)
{
    taken(_alloca(n));
}
void *__cdecl _alloca(unsigned long long);
void declared(int n)
{
    taken(_alloca(n));
}
