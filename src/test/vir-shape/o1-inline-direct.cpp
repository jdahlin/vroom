// -O1 inlines small callees of a directly built C++ function on VIR, as clang -O1's inliner
// does (-O2 alone did): a template called three times in a row leaves no call, and the
// arithmetic of each copy is in the caller (and, reassociated, one product and one addition).
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// CHECK-NOT: _Z3usei: call
// COUNT: _Z3usei: mul.*: 1
template <typename T> T step(T x)
{
    return 914237 * (x + 12345) - 13;
}
template <typename T> T chain(T x)
{
    return step(step(step(x)));
}
int use(int x)
{
    return chain(x);
}
