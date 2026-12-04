// An extern inline gnu_inline function keeps its declaration's visibility
// under -fvisibility-inlines-hidden, as clang: its symbol is the library's
// external definition (glibc's <ctype.h> islower when optimizing), so under
// -fPIC its address goes through the GOT.  vcc made it hidden and took the
// address PC-relative: LLVM's llc (function_ref<bool(int)> from islower in
// StringExtras.cpp) did not link as PIE.
extern "C" {
extern int lower(int) noexcept(true);
extern __inline __attribute__((__gnu_inline__)) int lower(int c) noexcept(true)
{
    return c >= 'a' && c <= 'z';
}
}
template <class F> __attribute__((noinline)) void *address(F &&f)
{
    return (void *)&f;
}
void *direct() { return (void *)&lower; }
void *through_reference() { return address(lower); }
int call(int c) { return lower(c); }
