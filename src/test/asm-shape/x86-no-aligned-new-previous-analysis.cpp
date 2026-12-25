/* the previous analysis: -fno-aligned-new: an over-aligned type is allocated and freed by the
 * functions without std::align_val_t.
 *
 * Why: the option was not read, and a C library without those functions has no
 * definition of them.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-sema2 -fno-aligned-new
 * MATCH: _Z4makev: _Znwm@
 * MATCH: _Z4freeP1S: _ZdlPvm@
 */
struct alignas(64) S {
    char c[64];
};
S *make()
{
    return new S;
}
void free(S *s)
{
    delete s;
}
