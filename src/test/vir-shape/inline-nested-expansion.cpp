// A function of a few calls is small, but not what its copy brings when each
// callee is inlined in turn: eight levels of three calls are 6561 leaves
// (std::variant's visitors in flang's Evaluate/tools.cpp: 18 times clang's
// code).  Each function is weighed with what was inlined into it
// (codegen/vir/build-attempt.cpp: virbuild_functions_reduce), so the top keeps calls of a lower level.
// ROW: none
// TARGETS: x64 a64
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// CHECK: _Z3topPi: call @\S*Level
// CHECK: _Z5shortPi: store
// CHECK-NOT: _Z5shortPi: call
template <int N> struct Level {
    static void run(int *p)
    {
        Level<N - 1>::run(p);
        Level<N - 1>::run(p + 1);
        Level<N - 1>::run(p + 2);
    }
};
template <> struct Level<0> {
    static void run(int *p)
    {
        p[p[0] & 7] ^= p[1] + 3;
    }
};
void top(int *p)
{
    Level<8>::run(p);
}
void short_(int *p) __asm__("_Z5shortPi");
void short_(int *p)
{
    Level<2>::run(p);
}
