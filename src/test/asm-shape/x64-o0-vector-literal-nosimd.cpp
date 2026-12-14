/* Without SIMD (-mno-sse2) a vector literal stays scalar stores: building it in a
 * register (the 16-byte literal path) made the function uncompilable ("VIR x86-64: no
 * SIMD") where it compiled before.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -mno-sse2
 * NO-MATCH: f: xmm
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
