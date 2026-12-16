// A template that unrolls itself 20 levels deep (loop_unroll's loop_inner_body) is inlined to the
// bottom: the inliner runs enough rounds that each level's copy has its callees inlined, so no
// call is left in `deep` and its twenty steps are in the function.
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// CHECK-NOT: _Z4deepPii: call
template <typename T> T step(T x)
{
    return 914237 * (x + 12345) - 13;
}
template <int F> struct Body {
    static void run(int *out, int n)
    {
        Body<F - 1>::run(out, n);
        out[F - 1] = step(n + F);
    }
};
template <> struct Body<0> {
    static void run(int *, int) {}
};
void deep(int *out, int n)
{
    Body<20>::run(out, n);
}
