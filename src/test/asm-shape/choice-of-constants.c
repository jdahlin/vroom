/* A choice of two constants that are one apart, or 0 and a power of two, is the comparison itself, with a shift and an
 * addition: no jump, no cmov.  In 64 bits too, in which the C front end has every int.
 *
 * Why: the rule was for 1 and 0 of 32 bits alone.  CPython's new_keys_object and _PyLong_New chose with jumps, which
 * GCC and clang do not.
 *
 * TARGET: x86_64-linux-gnu
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * NO-MATCH: truth: \sj[a-z]+\s|cmov|movsb|csel|cbn?z|b\.
 * NO-MATCH: apart: \sj[a-z]+\s|cmov|csel|cbn?z|b\.
 * NO-MATCH: bit: \sj[a-z]+\s|cmov|csel|cbn?z|b\.
 */
char truth(unsigned char u) { return u ? 1 : 0; }
long apart(int u) { return u ? 5 : 4; }
int bit(int u, int w) { return u < w ? 64 : 0; }
