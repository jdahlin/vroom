/* <arm_acle.h>'s memory tags are one instruction each, as clang's, and give a pointer of the type
 * they were given.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -ffreestanding -nostdinc -Isrc/headers -Isrc/headers/freestanding
 * MATCH: _Z6randomPi: irg x\d+, x\d+, x\d+\n
 * MATCH: _Z4nextPKc: addg x\d+, x\d+, #0, (#)?3\n
 * MATCH: _Z8excludedPv: gmi x\d+, x\d+, x\d+\n
 * MATCH: _Z4loadPv: ldg (x\d+), \[\1\]\n
 * MATCH: _Z3setPi: stg (x\d+), \[\1\]\n
 * MATCH: _Z8distancePiS_: subp x\d+, x\d+, x\d+\n
 */
#include <arm_acle.h>

int *random(int *p)
{
    return __arm_mte_create_random_tag(p, 1);
}
const char *next(const char *p)
{
    return __arm_mte_increment_tag(p, 3);
}
unsigned long excluded(void *p)
{
    return __arm_mte_exclude_tag(p, 2);
}
void *load(void *p)
{
    return __arm_mte_get_tag(p);
}
void set(int *p)
{
    __arm_mte_set_tag(p);
}
long distance(int *a, int *b)
{
    return __arm_mte_ptrdiff(a, b);
}
