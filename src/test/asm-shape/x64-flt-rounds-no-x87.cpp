/* [ext:gnu_library_builtins] __builtin_flt_rounds reads no control word without x87: 1, to nearest, as clang.
 *
 * Why: a kernel is compiled without it, and fnstcw may trap there.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -mno-80387
 * MATCH: _Z1fv: movl\t\$1, %eax
 * NO-MATCH: _Z1fv: fnstcw
 */
int f()
{
    return __builtin_flt_rounds();
}
