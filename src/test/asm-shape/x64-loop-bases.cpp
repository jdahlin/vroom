/* `w[pad + i] * c[i]` in a loop: w + pad is made in front of it, and one 64-bit counter indexes both
 * arrays by the scales that addresses have.
 *
 * Why: the kernels of SkBlurMask::BlurGroundTruth (Skia's blurrect_*, 1.8 times clang's cycles)
 * added, sign-extended and scaled both indexes each round.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: blur: movzbl	\(%r\w+,%r\w+,1\)
 * MATCH: blur: mulss	0?\(%r\w+,%r\w+,4\)
 * NO-MATCH: blur: cvtsi2ssl(?:[^\n]*\n)*	movslq
 * WITHOUT: blur: shlq
 */
extern "C" float blur(const float *w, const unsigned char *c, int pad)
{
    float sum = 0;
    for (int i = -pad; i <= pad; ++i)
        sum += w[pad + i] * c[i];
    return sum;
}
