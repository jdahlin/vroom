/* [impl.clang] in a GNU mode a declared alloca is __builtin_alloca on Windows too, as clang: no library there
 * has the function.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=gnu++20
 * MATCH: "?caller@@YAXH@Z": \tcallq\t___chkstk_ms\n(?:.*\n)*?\tcallq\ttaken\n
 */
extern "C" void *alloca(decltype(sizeof 0));
extern "C" void taken(void *);
void caller(int n)
{
    taken(alloca(n));
}
