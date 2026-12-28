/* A static function made of a few intrinsics is inlined where it is called more than once: a copy
 * of an intrinsic (always_inline, one return) adds its operation, not the call, the return and the
 * reads of its parameters it replaces.  streamvbyte's delta decoder called such a function, ten
 * instructions, for every four integers.
 *
 * TARGET: x86_64-linux-gnu
 * WITHOUT: decode: call
 */
typedef int v4si __attribute__((vector_size(16)));
typedef long long v2di __attribute__((vector_size(16)));
#define INTRINSIC static __inline__ __attribute__((always_inline, nodebug)) v2di

INTRINSIC add(v2di a, v2di b)
{
	return (v2di)((v4si)a + (v4si)b);
}
INTRINSIC up_one(v2di a)
{
	return (v2di)__builtin_shufflevector((v4si){}, (v4si)a, 0, 4, 5, 6);
}
INTRINSIC up_two(v2di a)
{
	return (v2di)__builtin_shufflevector((v4si){}, (v4si)a, 0, 0, 4, 5);
}
INTRINSIC last(v2di a)
{
	return (v2di)__builtin_shufflevector((v4si)a, (v4si)a, 3, 3, 3, 3);
}
static v2di sums(v2di *out, v2di lanes, v2di before)
{
	v2di moved = up_one(lanes);
	before = last(before);
	lanes = add(lanes, moved);
	moved = up_two(lanes);
	lanes = add(lanes, before);
	lanes = add(lanes, moved);
	*out = add(add(lanes, up_one(before)), up_two(before));
	return lanes;
}
void decode(v2di *out, const v2di *in, long n)
{
	v2di before = {};
	for (long i = 0; i < n; i += 2) {
		before = sums(out + i, in[i], before);
		before = sums(out + i + 1, in[i + 1], before);
	}
}
