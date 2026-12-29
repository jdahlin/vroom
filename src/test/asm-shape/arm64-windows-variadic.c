/* Microsoft, "ARM64 ABI conventions", addendum: variadic functions: every
 * argument, a double or a struct of floats too, is in x0-x7, then on the
 * stack; a struct may be split between them (clang's caller does not split
 * it, its callee does).
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O1
 * MATCH: a_double: \tmov\tx1, #0x3ff0000000000000\n
 * MATCH: a_struct_of_floats: \.inst\t0x9e66000[0-9a-f]\n
 * MATCH: a_split_struct: \tmov\tx7, x\d+\n
 * MATCH: a_split_struct: \tstr\tx\d+, \[sp\]\n
 * MATCH: a_definition: \tsub\tsp, sp, #64\n\t\.seh_stackalloc\t64\n\tstp\tx29, x30, \[sp, #-16\]!
 * MATCH: a_definition: \tstr\tx7, \[x29, #72\]\n
 */
struct floats {
    float x, y;
};
struct two {
    long long x, y;
};
int f(int n, ...);
int a_double(int n)
{
    return f(n, 1.0);
}
int a_struct_of_floats(int n, struct floats s)
{
    return f(n, s);
}
int a_split_struct(int n, struct two s)
{
    return f(n, 1, 2, 3, 4, 5, 6, s) + 1;
}
int a_definition(int n, ...)
{
    __builtin_va_list l;
    __builtin_va_start(l, n);
    int r = __builtin_va_arg(l, int);
    __builtin_va_end(l);
    return r;
}
