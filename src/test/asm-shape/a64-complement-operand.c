/* A complement that one instruction reads is that instruction's: bic, orn, eon, bics.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: cleared: mvn
 * MATCH: cleared: \tbic\tx0, x0, x1
 * MATCH: cleared_shifted: \tbic\tx0, x0, x1, lsl #3
 * MATCH: joined: \torn\tw0, w0, w1
 * MATCH: differs: \teon\tx0, x0, x1
 * MATCH: word_of_long: \tbic\tw0, w0, w1
 * MATCH: is_subset: \tbics\txzr, x0, x1
 * (the complement of a word has zeros above, which bic of x registers would not)
 * MATCH: long_of_word: \tmvn\t|\torn\tw\d+, wzr
 */
unsigned long cleared(unsigned long a, unsigned long b)
{
    return a & ~b;
}
unsigned long cleared_shifted(unsigned long a, unsigned long b)
{
    return a & ~(b << 3);
}
unsigned joined(unsigned a, unsigned b)
{
    return a | ~b;
}
unsigned long differs(unsigned long a, unsigned long b)
{
    return a ^ ~b;
}
unsigned word_of_long(unsigned a, unsigned long b)
{
    return a & (unsigned)~b;
}
int is_subset(unsigned long a, unsigned long b)
{
    return (a & ~b) == 0;
}
unsigned long long_of_word(unsigned long a, unsigned b)
{
    return a | ~b;
}
