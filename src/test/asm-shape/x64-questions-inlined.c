/* What __builtin_constant_p and __builtin_object_size ask about a parameter is
 * answered once the call is inlined, and an assembly operand that must be a
 * constant may be one then: the Linux kernel's checks are written so.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: known: movl\t\$1, %eax
 * MATCH: unknown: (xorl\t%eax, %eax|movl\t\$0, %eax)
 * MATCH: room: movl\t\$20, %eax
 * MATCH: no_room: movq\t\$-1, %rax
 * COUNT: fits: call|jmp: 0
 * MATCH: number: bit \$5
 * MATCH: address: at table\+8
 */
#define INLINE static inline __attribute__((always_inline))

extern void does_not_fit(void) __attribute__((error("does not fit")));

INLINE int is_constant(int x)
{
    return __builtin_constant_p(x);
}
INLINE __SIZE_TYPE__ bytes(char *p)
{
    return __builtin_object_size(p, 0);
}
INLINE void check(int x)
{
    if (!__builtin_constant_p(x) || x > 8)
        does_not_fit();
}
INLINE void bit(int x)
{
    __asm__ volatile("# bit %0" ::"i"(x));
}
INLINE void at(const int *p)
{
    __asm__ volatile("# at %c0" ::"i"(p));
}

int known(void)
{
    return is_constant(5);
}
int unknown(int x)
{
    return is_constant(x);
}
__SIZE_TYPE__ room(void)
{
    char b[24];
    __asm__ volatile("" ::"r"(b));
    return bytes(b + 4);
}
__SIZE_TYPE__ no_room(char *p)
{
    return bytes(p);
}
void fits(void)
{
    check(3);
}
void number(void)
{
    bit(5);
}
int table[4];
void address(void)
{
    at(&table[2]);
}
