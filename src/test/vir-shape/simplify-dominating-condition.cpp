// simplify: a comparison decided by the branch into its block (gcc's
// 20041114-1): after `var <= 0` was false, (unsigned)(var - 1) is below
// UINT_MAX.  The zero-extended compare becomes a 32-bit one, ult UINT_MAX
// becomes ne, var - 1 ne -1 becomes var ne 0, which var > 0 decides.  An
// unsigned fact decides a signed question only where all its numbers have the same sign bit.
// ROW: simplify
// FLAGS: -fno-inline
// STAGE: simplify
// CHECK-NOT: _Z3fooi: icmp\.(ult|ne)
// CHECK-NOT: _Z3fooi: sub
// CHECK: _Z3fooi: br b\d+\(1\)
// CHECK-NOT: _Z3bari: icmp\.ult
// CHECK-NOT: _Z5mixedj: icmp\.slt
// CHECK: _Z7crossesj: icmp\.ult
// CHECK: _Z7crossesj: icmp\.slt
// CHECK: _Z7crossesj: call
void link_failure();
void foo(int var)
{
    if (!(var <= 0 || ((unsigned long)(unsigned)(var - 1) < 4294967295u)))
        link_failure();
}
void bar(int x)
{
    if (x > 10 && x < 5)
        link_failure();
}
void mixed(unsigned x)
{
    if (x < 100u && (int)x < 0)
        link_failure();
}
void crosses(unsigned x)
{
    if (x < 0x90000000u && (int)x < 0)
        link_failure();
}
