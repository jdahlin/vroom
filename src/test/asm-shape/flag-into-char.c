/* `bits |= 1` of a char: the sum of two chars' bits is a char, so nothing is extended behind the
 * or, and the choice is a conditional move (vir/pass/simplify/rules.cpp:
 * value_sign_extended_bytes).
 *
 * Why: the extension made the arm three instructions, too long for if-conversion, and the branch
 * on a compressed bit, which nothing predicts, was half of llvm-test-suite's huffbench.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: pack: orl\s+\$1.*\n(?:.*\n)?\s+cmov
 */
unsigned long pack(const unsigned *code, unsigned long mask, long n, char *out)
{
    unsigned long length = 0;
    char bits = 0;
    int count = 0;

    for (long i = 0; i < n; i++) {
        if (count == 7) {
            out[length++] = bits;
            count = 0;
            bits = 0;
        } else {
            count++;
            bits <<= 1;
        }
        if (code[i] & mask)
            bits |= 1;
        mask >>= 1;
    }
    return length;
}
