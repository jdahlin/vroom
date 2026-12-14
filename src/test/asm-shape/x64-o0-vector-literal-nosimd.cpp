/* Without SIMD (-mno-sse2, -mgeneral-regs-only, the x86 kernel's flags) nothing is built or
 * moved through a vector register: a vector literal stays scalar stores (building it in a
 * register made the function uncompilable, "VIR x86-64: no SIMD"), inline block fills and
 * copies are 8-byte moves, a record passed by value is copied to the stack by 8 bytes, and
 * the variadic prologue saves no xmm register (va_start's fp_offset is past them).
 * bench/vcc-x86.py --fpcheck finds the same over the C suites.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -mno-sse2
 * NO-MATCH: f: xmm
 * NO-MATCH: zero40: xmm
 * NO-MATCH: copy40: xmm
 * NO-MATCH: pass40: xmm
 * NO-MATCH: variadic: xmm
 */
typedef int V __attribute__((vector_size(16)));
extern "C" void f(int a, int b, int c, int d, int *out)
{
	V x = {a, b, c, d};
	out[0] = x[0];
	out[1] = x[1];
	out[2] = x[2];
	out[3] = x[3];
}

struct Block40 { long long w[5]; };
extern "C" void take(Block40);
extern "C" void zero40(Block40 *p)
{
	*p = Block40{};
}
extern "C" void copy40(Block40 *to, const Block40 *from)
{
	*to = *from;
}
extern "C" void pass40(const Block40 *p)
{
	take(*p);
}
extern "C" int variadic(int n, ...)
{
	__builtin_va_list ap;
	__builtin_va_start(ap, n);
	int x = __builtin_va_arg(ap, int);
	__builtin_va_end(ap);
	return x;
}
