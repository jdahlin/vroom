/* Whether bit k is set: the word shifted down and a branch on its lowest bit, without the 1 and the mask of the count.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * MATCH: word: \tlsr\tx\d+, x\d+, x1\n\ttbn?z\tw\d+, #0,
 * NO-MATCH: word: \tand\t|\tlsl\t
 * MATCH: value: \tlsr\tw0, w0, w1\n\tand\tw0, w0, #0x1\n
 */
void hit(void);
void word(const unsigned long *w, unsigned long k) { if (w[k >> 6] & 1ul << (k & 63)) hit(); }
int value(unsigned m, int k) { return (m & 1u << k) != 0; }
