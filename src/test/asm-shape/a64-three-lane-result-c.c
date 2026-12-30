/* [impl.clang] a vector result of three 1-byte lanes is in w0, w1 and w2, a
 * lane each, on every arm64 system: LLVM has no vector register for it, as it
 * has for two or four lanes, which are widened to fill d0.  (C had the lanes
 * in d0, as if there were four.)
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O0 -O1 -O2 -O3
 * FLAGS: -std=c11 -fvir-verify
 * NO-MATCH: triple: \t\.inst\t0x9e670000\n
 * MATCH: triple: \t(ldrb|ubfm)\tw1,
 * MATCH: triple: \t(ldrb|ubfm)\tw2,
 * NO-MATCH: store: \t\.inst\t0x9e660000\n
 * MATCH: store: \tbl\tcallee\n
 * MATCH: store: \t(strb\tw1, |ubfm\tw1, w1, )
 * MATCH: store: \t(strb\tw2, |ubfm\tw[0-9]+, w2, )
 */
typedef unsigned char Triple __attribute__((ext_vector_type(3)));

Triple triple(Triple *from)
{
    return *from;
}
Triple callee(void);
void store(Triple *out)
{
    *out = callee();
}
