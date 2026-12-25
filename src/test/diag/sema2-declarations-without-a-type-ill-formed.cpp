/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.type]/3, [diff.cpp03.dcl.dcl]/1: declarations that name no type, and
   C++03's storage-class-specifier auto */
const b;
static x = 3;
const f(const a)
{
    if (const n = 0) {
    }
    for (const n = 0; const m = 0;) {
    }
    (void)sizeof(const);
    (void)[](const) {};
    auto int i = 1;
    auto int g();
    int(i);
    return i;
}
struct S {
    const n;
};
int uses = f(1);
