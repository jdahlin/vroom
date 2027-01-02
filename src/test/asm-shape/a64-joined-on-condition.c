/* A set that a loop adds to on a condition: no branch but the loop's, and the narrow type's extensions are not counted as
 * the arm's work.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: set: \tcsel\tw\d+, w\d+, wzr, ne\n\torr\t
 * NO-MATCH: set: \tcbn?z\t|\ttbn?z\t
 */
unsigned set(const unsigned char *p, int n)
{
    unsigned short used = 0;
    for (int i = 0; i < n; i++)
        if (p[i])
            used |= (unsigned short)(1u << p[i]);
    return used;
}
