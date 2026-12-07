/* zlib 1.4's `*++scan == *++match` chains (deflate.c longest_match): the second byte is compared
 * from memory, `cmpb 1(%rsi), %al`.
 *
 * Why: the pointer increments stood between that load and its compare (a load folds into the
 * compare after it only when they are neighbours), and then a `jne` read the flags past a `leaq`,
 * so the compare also became a setne and a test.  The increment sink puts increments behind a
 * compare of a load (vir/pass/increment-sink.cpp), and a branch reads the flags of a compare
 * across additions that leave them (arch/x64/vir/folds.cpp, x64_vir_condition_lower).
 * Without the sink the two pointers are copied round the loop (movq).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: chain: cmp
 * WITHOUT: chain: set.*
 * WITHOUT: chain: movq
 */
int chain(unsigned char *s, unsigned char *m, unsigned char *end)
{
    do {
    } while (*++s == *++m && s < end);
    return s - end;
}
