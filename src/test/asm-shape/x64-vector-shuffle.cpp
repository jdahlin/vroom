/* __builtin_shufflevector in whole registers (arch/x64/codegen/lane-shuffles.cpp).
 *
 * Why: a 256- or 512-bit shuffle went lane by lane through general registers and the
 * frame; Skia's load and store stages took a thousand instructions where clang takes
 * fifty.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -march=x86-64-v4
 * MATCH: _Z10interleaveRDv16_fRKS_S2_: vpunpckldq\s.*%zmm
 * NO-MATCH: _Z10interleaveRDv16_fRKS_S2_: movs[sl]
 * MATCH: _Z4evenRDv16_fRKS_S2_: vpermi2d\s
 * NO-MATCH: _Z4evenRDv16_fRKS_S2_: movs[sl]
 * MATCH: _Z8reversedRDv16_fRKS_: vpermd\s
 * MATCH: _Z6joinedRDv16_fRKDv8_fS3_: vinserti64x4\s
 * NO-MATCH: _Z6joinedRDv16_fRKDv8_fS3_: vpermi2d
 * NO-MATCH: _Z4highRDv8_fRKDv16_f: vperm
 * Never: lanes from three 128-bit parts of xmm registers' worth have no one instruction.
 * NO-MATCH: _Z5threeRDv4_fRKDv16_f: vpermd
 * To do: bytes across the halves (vpermi2w, vpshufb) go lane by lane.
 * NO-MATCH: _Z5wordsRDv32_sRKS_: vpermi2w
 */
typedef float V __attribute__((vector_size(64)));
typedef float H __attribute__((vector_size(32)));
typedef float Q __attribute__((vector_size(16)));
typedef short W __attribute__((vector_size(64)));
void interleave(V &r, const V &a, const V &b)
{
    r = __builtin_shufflevector(a, b, 0, 16, 1, 17, 4, 20, 5, 21, 8, 24, 9, 25,
                                12, 28, 13, 29);
}
void even(V &r, const V &a, const V &b)
{
    r = __builtin_shufflevector(a, b, 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22,
                                24, 26, 28, 30);
}
void reversed(V &r, const V &a)
{
    r = __builtin_shufflevector(a, a, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4,
                                3, 2, 1, 0);
}
void joined(V &r, const H &a, const H &b)
{
    r = __builtin_shufflevector(a, b, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                                13, 14, 15);
}
void high(H &r, const V &a)
{
    r = __builtin_shufflevector(a, a, 8, 9, 10, 11, 12, 13, 14, 15);
}
void three(Q &r, const V &a)
{
    r = __builtin_shufflevector(a, a, 0, 4, 8, 12);
}
void words(W &r, const W &a)
{
    r = __builtin_shufflevector(a, a, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21,
                                20, 19, 18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8,
                                7, 6, 5, 4, 3, 2, 1, 0);
}
