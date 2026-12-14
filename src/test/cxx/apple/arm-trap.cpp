// [ext:clang_arm_acle] __builtin_arm_trap (imm) on arm64: brk #imm.
// CHECK: __Z1fv: (.*\n)*?\tbrk\t#0x1234\n
void f()
{
    __builtin_arm_trap(0x1234);
}
