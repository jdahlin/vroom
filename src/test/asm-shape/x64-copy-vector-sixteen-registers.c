/*
 * A 512-byte vector copied with AVX2 alone: sixteen 32-byte loads, then sixteen stores, the last
 * at offset 480.
 *
 * Why: the builder kept the loaded parts in an array of eight, enough for 64-byte registers only,
 * and wrote the ninth to the sixteenth part past its end (doc/REVIEW-codegen-2026-12-25.md).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2
 * TEXT: copy: vmovups\t256\(%rsi\), %ymm
 * TEXT: copy: vmovups\t%ymm[0-9]+, 256\(%rdi\)
 * TEXT: copy: vmovups\t%ymm[0-9]+, 480\(%rdi\)
 */
typedef long long V __attribute__((vector_size(512)));

void copy(V *d, const V *s)
{
	*d = *s;
}
