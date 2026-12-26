/* [impl.clang] _alloca declared in a block is __builtin_alloca.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=c++20
 * MATCH: "?caller@@YAXH@Z": \tcallq\t___chkstk_ms\n(?:.*\n)*?\tcallq\ttaken\n
 */
extern "C" void taken(void *);
void caller(int n)
{
    extern void *_alloca(unsigned long long);
    taken(_alloca(n));
}
