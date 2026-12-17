/* diag-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
__pragma(warning(push))
int a;
#define S __pragma(pack(push,1)) struct s { char c; int i; }; __pragma(pack(pop))
S
static_assert(sizeof(s) == 5);
