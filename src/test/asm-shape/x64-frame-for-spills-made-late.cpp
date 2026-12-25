/* A frame that only spills and saved registers need stands behind the early returns too
 * (SPEC-vir.md 15.12).
 *
 * Why: which block spills is known when the values have their registers, and the place of the
 * prologue was chosen before that.  Skia's SkMatrixPriv::MapRect, whose perspective half calls
 * nothing, moved the stack pointer for the affine half (mapRect_m4_t, 1.03 to 1.08 times clang's
 * instructions).
 *
 * change: saved registers in one half (ORDER of the text: retq, then the save); spilled floats;
 * both beside a return that the two halves share.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: saved: retq(.|\n)*%rbx, -?\d*\(%rsp\)
 * NO-TEXT: saved: %rbx, -?\d*\(%rsp\)(.|\n)*testq\t%rsi
 * TEXT: spilled: retq(.|\n)*subq\t\$\d+, %rsp
 * NO-TEXT: spilled: subq\t\$\d+, %rsp(.|\n)*testq\t%rdi
 *
 * keep, never: every way needs the registers; the values live from the entry are saved there
 * NO-TEXT: every: retq(.|\n)*movq\t%rbx, -?\d*\(%rsp\)
 */
typedef unsigned long long Word;
extern "C" Word saved(const Word *p, Word n)
{
    if (!n)
        return p[0] + 1;
    Word a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8],
         j = p[9];
    return (a ^ b) * (c ^ d) + (e ^ f) * (g ^ h) + (i ^ j) * (a + j) + (b ^ e) * (d + h) +
           (c + i) * (f ^ n) + (g ^ a) * (b + f);
}
extern "C" float spilled(const float *p, float x)
{
    if (!p)
        return x + 1;
    const float v0 = p[0] * x, v1 = p[1] * x, v2 = p[2] * x, v3 = p[3] * x,
                v4 = p[4] * x, v5 = p[5] * x, v6 = p[6] * x, v7 = p[7] * x,
                v8 = p[8] * x, v9 = p[9] * x, v10 = p[10] * x, v11 = p[11] * x,
                v12 = p[12] * x, v13 = p[13] * x, v14 = p[14] * x, v15 = p[15] * x,
                v16 = p[16] * x, v17 = p[17] * x;
    float s = 1;
    s = s * v0 + v17; s = s * v1 + v16; s = s * v2 + v15;
    s = s * v3 + v14; s = s * v4 + v13; s = s * v5 + v12;
    s = s * v6 + v11; s = s * v7 + v10; s = s * v8 + v9;
    s = s * v9 + v8; s = s * v10 + v7; s = s * v11 + v6;
    s = s * v12 + v5; s = s * v13 + v4; s = s * v14 + v3;
    s = s * v15 + v2; s = s * v16 + v1; s = s * v17 + v0;
    return s;
}
extern "C" Word every(const Word *p, Word n)
{
    Word a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8],
         j = p[9];
    Word r = (a ^ b) * (c ^ d) + (e ^ f) * (g ^ h) + (i ^ j) * (a + j) + (b ^ e) * (d + h) +
             (c + i) * (f ^ n) + (g ^ a) * (b + f);
    if (!n)
        return r + 1;
    return r * n;
}
