/* Stockfish 17.1's NNUE accumulator update (nnue_accumulator.cpp), reduced: three arrays of
 * 32-byte vectors walked by an unsigned index.  The loop steps one byte offset by 32 and
 * compares it with 6144; no shift or copy of the index is left in it.
 *
 * Why: the address of a[i] is a + zext(i) * 32, and the lowering made it again each round
 * (`movq %rax, %r8; shlq $5, %r8`, the index's own `leal` and compare: nine instructions
 * around four vector ones).  induction-offsets (vir/pass/induction-offsets.cpp) gives the
 * loop a counter of zext(i) * 32 and moves the exit compare onto it, which it may since
 * i < 192 where the add runs; i then goes.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2
 * WITH: update: cmpq
 * WITHOUT: update: shl.*
 * WITHOUT: update: movq
 */
typedef short v16 __attribute__((vector_size(32)));

void update(v16 *restrict out, const v16 *a, const v16 *b, const v16 *c)
{
	for (unsigned i = 0; i < 192; ++i)
		out[i] = a[i] - b[i] + c[i];
}
