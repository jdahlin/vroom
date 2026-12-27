/* [ext:gnu_library_builtins] arm64's hint and barrier builtins: the
 * instruction's word, a barrier's constant operand in bits 8-11 (as clang:
 * isb sy, dmb ish, dsb osh).
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z5hintsv: (.*\n)*?\t\.inst\t0xd503201f\n\t\.inst\t0xd503203f\n\t\.inst\t0xd503205f\n\t\.inst\t0xd503207f\n\t\.inst\t0xd503209f\n\t\.inst\t0xd50320bf\n\t\.inst\t0xd5033f5f\n\t\.inst\t0xd5033fdf\n\t\.inst\t0xd5033bbf\n\t\.inst\t0xd503339f\n
 */
void hints()
{
    __builtin_arm_nop();
    __builtin_arm_yield();
    __builtin_arm_wfe();
    __builtin_arm_wfi();
    __builtin_arm_sev();
    __builtin_arm_sevl();
    __builtin_arm_clrex();
    __builtin_arm_isb(15);
    __builtin_arm_dmb(11);
    __builtin_arm_dsb(3);
}
