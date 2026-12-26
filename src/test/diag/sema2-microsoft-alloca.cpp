/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
/* [impl.clang]: _alloca is a builtin: neither defined nor declared with C language linkage as another function */
extern "C" void *_alloca(unsigned long long)
{
    return nullptr;
}
namespace inner
{
extern "C" char *_alloca(int);
}
