/* An arm that stands behind a short loop goes on with the next round itself.
 *
 * Why: it jumped back to the end of the round, and from there to the top.  CPython unpacks a list so, and its small
 * integers all take the arm guessed to be seldom (a negative count): 12% of pyperformance's unpack_sequence
 * (vir/pass/tail-duplication.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * COUNT: take: ^\taddq\t\$8, %rdi: 2
 * COUNT: take: ^\ttestl: 4
 */
struct object {
    int count;
};

void take(unsigned long *to, struct object **items, int n)
{
    for (int i = n; --i >= 0;) {
        struct object *o = items[i];
        if (o->count < 0) {
            *to++ = (unsigned long)o | 1;
        } else {
            o->count++;
            *to++ = (unsigned long)o;
        }
    }
}
