// [ext:gnu_library_builtins] __builtin_arm_clz and __builtin_arm_clz64: one
// clz, defined of zero (no zero test around it), as clang.
// CHECK: __Z1aj: (.*\n)*?\tclz\tw\d+, w\d+\n
// CHECK: __Z1by: (.*\n)*?\tclz\tx\d+, x\d+\n
unsigned a(unsigned x)
{
    return __builtin_arm_clz(x);
}
unsigned b(unsigned long long x)
{
    return __builtin_arm_clz64(x);
}
