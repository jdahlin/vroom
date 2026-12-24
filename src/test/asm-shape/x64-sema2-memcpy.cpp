/* sema2: memcpy of a constant size up to 128 bytes is the copy, not a call
 * ([ext:gnu_library_builtins]), by __builtin_memcpy or the program's
 * declaration of the C library's function; a function of the name in a
 * namespace, or of another size, is called.
 *
 * Why: as a call, the address of a local leaves the function, which then
 * can make no sibling call (a deep recursion overflowed the stack).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * NO-MATCH: _Z5plainPvPKv: memcpy
 * NO-MATCH: _Z6globalPvPKv: memcpy
 * NO-MATCH: _Z7builtinPvPKv: memcpy
 * NO-MATCH: _Z4usedPvPKv: memcpy
 * MATCH: _Z5otherPvPKv: memcpy
 * MATCH: _Z5largePvPKv: memcpy
 */
extern "C" void *memcpy(void *, const void *, unsigned long);
namespace std
{
using ::memcpy;
}
namespace own
{
void *memcpy(void *, const void *, unsigned long);
}
void plain(void *a, const void *b) { memcpy(a, b, 16); }
void global(void *a, const void *b) { ::memcpy(a, b, 16); }
void builtin(void *a, const void *b) { __builtin_memcpy(a, b, 16); }
void used(void *a, const void *b) { std::memcpy(a, b, 16); }
void other(void *a, const void *b) { own::memcpy(a, b, 16); }
void large(void *a, const void *b) { memcpy(a, b, 200); }
