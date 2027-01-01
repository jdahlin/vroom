/* Where several ways meet, the values are where the usual way has them: it loads nothing that the code behind does not
 * read.
 *
 * Why: they were where the way with the most of them in registers had them, however seldom it runs.  In zlib's
 * longest_match() that was the way behind a long match, and each of the other candidates loaded three values that
 * nothing read, and lost two that the next round read: a tenth of the instructions of its compression.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * MATCH: longest: \tmovzwl\t[^#]*\tsubl\t\$1, %[a-z0-9]+\n\tjne\t
 */
struct state {
    unsigned char *window;
    unsigned short *prev;
    unsigned mask, limit, start, best, nice, good, chain, look, found;
};

unsigned longest(struct state *s, unsigned at)
{
    unsigned chain = s->chain, limit = s->limit, mask = s->mask;
    unsigned short *prev = s->prev;
    unsigned char *scan = s->window + s->start, *end = scan + 258;
    int best = (int)s->best, nice = (int)s->nice;
    unsigned char last = scan[best], before = scan[best - 1];

    if (s->best >= s->good)
        chain >>= 2;
    if ((unsigned)nice > s->look)
        nice = (int)s->look;
    do {
        unsigned char *match = s->window + at;

        if (match[best] != last || match[best - 1] != before ||
            *match != *scan || *++match != scan[1])
            continue;
        scan += 2, match++;
        do {
        } while (*++scan == *++match && *++scan == *++match &&
                 *++scan == *++match && *++scan == *++match && scan < end);
        int length = 258 - (int)(end - scan);
        scan = end - 258;
        if (length > best) {
            s->found = at;
            best = length;
            if (length >= nice)
                break;
            last = scan[best];
            before = scan[best - 1];
        }
    } while ((at = prev[at & mask]) > limit && --chain != 0);
    return (unsigned)best <= s->look ? (unsigned)best : s->look;
}
