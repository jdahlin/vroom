/* The AVX-512 VNNI dot product of bytes is one instruction in C++ too, with its operands in
 * registers.
 *
 * Why: it was clang's recorded code for the builtin, which reads its operands from the frame,
 * writes its result there and ends with a vzeroupper: Stockfish's search with its AVX-512 VNNI
 * networks took 15.2 G cycles where clang's takes 7.9 G; 8.6 G with the instruction.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx512f -mavx512bw -mavx512vl -mavx512vnni
 * MATCH: _Z4wideDv8_xS_S_: vpdpbusd\s+%zmm2, %zmm1, %zmm0
 * NO-MATCH: _Z4wideDv8_xS_S_: \(%rsp\)|vzeroupper|\.byte
 * MATCH: _Z4halfDv4_xS_S_: vpdpbusd
 * NO-MATCH: _Z4halfDv4_xS_S_: \(%rsp\)|vzeroupper|\.byte
 */
#include <immintrin.h>
__m512i wide(__m512i sums, __m512i x, __m512i y)
{
    return _mm512_dpbusd_epi32(sums, x, y);
}
__m256i half(__m256i sums, __m256i x, __m256i y)
{
    return _mm256_dpbusd_epi32(sums, x, y);
}
