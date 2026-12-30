//% requires arch=aarch64
/* The atomic functions other compilers' objects call, each of them on values that carry into
   the bytes beside, by the loops and, where the processor has them, by the instructions; and
   four threads that count together. */
#include <pthread.h>
#include <string.h>

typedef unsigned __int128 u128;
extern __attribute__((visibility("hidden"))) unsigned char __aarch64_have_lse_atomics;
static unsigned wrong;

/* the value, with bytes on both sides that must stay */
#define GUARDED(T) static _Alignas(16) struct { T before, value, after; } at

#define FETCH(NAME, T, SIZE, ORDER, EXPECTED)                                     \
    {                                                                             \
        T __aarch64_##NAME##SIZE##_##ORDER(T, T *);                               \
        GUARDED(T);                                                               \
        T memory = (T)0xf1e2d3c4b5a69788u, operand = (T)0x123456789abcdef9u;      \
        at.before = at.after = (T)0x5a5a5a5a5a5a5a5au;                            \
        at.value = memory;                                                        \
        T old = __aarch64_##NAME##SIZE##_##ORDER(operand, &at.value);             \
        wrong += old != memory || at.value != (T)(EXPECTED) ||                    \
                 at.before != (T)0x5a5a5a5a5a5a5a5au || at.after != at.before;    \
    }
#define SWAP(T, SIZE, ORDER)                                                      \
    {                                                                             \
        T __aarch64_cas##SIZE##_##ORDER(T, T, T *);                               \
        GUARDED(T);                                                               \
        T memory = (T)(((u128)0xf1e2d3c4b5a69788u << 64) | 0xf9e8d7c6b5a49382u);  \
        T operand = (T)(((u128)0x1122334455667788u << 64) | 0x99aabbccddeeff01u); \
        at.before = at.after = 0x5a;                                              \
        at.value = memory;                                                        \
        T old = __aarch64_cas##SIZE##_##ORDER(operand, 1, &at.value);             \
        wrong += old != memory || at.value != memory;                             \
        old = __aarch64_cas##SIZE##_##ORDER(memory, operand, &at.value);          \
        wrong += old != memory || at.value != operand;                            \
        wrong += at.before != 0x5a || at.after != 0x5a;                           \
    }
#define ORDERS(EACH, ...)                                                         \
    EACH(__VA_ARGS__, relax) EACH(__VA_ARGS__, acq) EACH(__VA_ARGS__, rel)        \
    EACH(__VA_ARGS__, acq_rel) EACH(__VA_ARGS__, sync)
#define FETCHES(T, SIZE, ORDER)                                                   \
    FETCH(swp, T, SIZE, ORDER, operand)                                           \
    FETCH(ldadd, T, SIZE, ORDER, memory + operand)                                \
    FETCH(ldclr, T, SIZE, ORDER, memory & ~operand)                               \
    FETCH(ldeor, T, SIZE, ORDER, memory ^ operand)                                \
    FETCH(ldset, T, SIZE, ORDER, memory | operand)                                \
    SWAP(T, SIZE, ORDER)

static void each(void)
{
    ORDERS(FETCHES, unsigned char, 1)
    ORDERS(FETCHES, unsigned short, 2)
    ORDERS(FETCHES, unsigned, 4)
    ORDERS(FETCHES, unsigned long, 8)
    ORDERS(SWAP, u128, 16)
}

static unsigned long counted;
static unsigned short counted_by_swap;
unsigned long __aarch64_ldadd8_relax(unsigned long, unsigned long *);
unsigned short __aarch64_cas2_acq_rel(unsigned short, unsigned short, unsigned short *);

static void *count(void *unused)
{
    for (int i = 0; i < 5000; i++) {
        __aarch64_ldadd8_relax(3, &counted);
        for (unsigned short seen = 0, found;; seen = found) {
            found = __aarch64_cas2_acq_rel(seen, seen + 1, &counted_by_swap);
            if (found == seen)
                break;
        }
    }
    return unused;
}

static int round_with(int instructions)
{
    pthread_t threads[4];

    __aarch64_have_lse_atomics = (unsigned char)instructions;
    each();
    counted = counted_by_swap = 0;
    for (int i = 0; i < 4; i++)
        if (pthread_create(&threads[i], 0, count, 0))
            return 0;
    for (int i = 0; i < 4; i++)
        pthread_join(threads[i], 0);
    return counted == 60000 && counted_by_swap == 20000;
}

int main(void)
{
    int instructions = __aarch64_have_lse_atomics;
    if (!round_with(0) || wrong)
        return 1;
    if (instructions && (!round_with(1) || wrong))
        return 2;
    return 0;
}
