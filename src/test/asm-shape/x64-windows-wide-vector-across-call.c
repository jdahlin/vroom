/* A 256-bit value live across a call is not in ymm6-ymm15 on Windows x64.
 *
 * Why: the Microsoft convention keeps only the low 128 bits of xmm6-xmm15 across a call, so the callee
 * (printf, in cxx-run's vir-direct-x86-operators) may leave the upper half undefined.  vcc kept the
 * value in ymm6 and printed zeros for its upper lanes at -O1 and above.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -mavx2
 * NO-MATCH: keep: %ymm(6|7|8|9|10|11|12|13|14|15)\b
 */
typedef int v8si __attribute__((vector_size(32)));

void use(void);

v8si keep(const v8si *p)
{
	v8si a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7];

	use();
	return a + b * c - d + e * f - g + h;
}
