/* [ext:gnu_library_builtins] __builtin_flt_rounds on arm64: FPCR's RMode field
 * (mrs x, FPCR is an .inst in -S) as FLT_ROUNDS reads it, (fpcr + (1 << 22)) >> 22 & 3, as clang.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z1fv: (.*\n)*?\t\.inst\t0xd53b4400\n(.*\n)*?\tadd\tx\d+, x\d+, #1024, lsl #12\n(.*\n)*?\tubfm\tx\d+, x\d+, #22, #63\n(.*\n)*?\tand\tw\d+, w\d+, #0x3\n
 */
int f()
{
    return __builtin_flt_rounds();
}
