/* An expected `a || (b && c)` that an inline function returns is three branches, no value made of the last two.
 *
 * Why: compiled alone, the function made a value of the conditions (setcc, cmov); inlined, the value was tested for 0.
 * CPython's allocator asks this at every free (address_in_range).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * COUNT: put: ^\tset[a-z]+\t: 0
 * COUNT: put: ^\tcmov[a-z]+\t: 0
 */
struct range {
    int high, low;
};
void given(void *), taken(void *);
static int used(struct range *map, unsigned long p)
{
    if (!map)
        return 0;
    int high = map[p >> 20 & 63].high, tail = (int)(p & 0xfffff);
    return tail < map[p >> 20 & 63].low || (tail >= high && high != 0);
}
void put(struct range *map, void *p)
{
    if (__builtin_expect(!used(map, (unsigned long)p), 0))
        taken(p);
    else
        given(p);
}
