/* A call of the function to itself whose result is added to, multiplied, masked ... becomes a jump
   (vir/pass/tail-recursion.cpp): the operations in another order, results the same, also where they
   overflow, with returns of several kinds, calls whose order shows, and too deep for a stack. */
extern int printf(const char *, ...);

struct node {
    struct node *next;
    int value;
};
static int calls;

#define NI __attribute__((noinline))
NI unsigned long fib(unsigned long n)
{
    if (n < 2)
        return 1;
    return fib(n - 2) + fib(n - 1);
}
NI int factorial(int n) { return n <= 1 ? 1 : n * factorial(n - 1); }
NI int length(struct node *n) { return n ? 1 + length(n->next) : 0; }
NI int all_bits(struct node *n)
{
    if (!n)
        return 0;
    if (n->value & 1)
        return all_bits(n->next); /* (no operation) */
    return n->value | all_bits(n->next);
}
NI long common_bits(struct node *n)
{
    return n ? n->value & common_bits(n->next) : -1;
}
/* two operations: one stays a call */
NI unsigned mixed(unsigned n)
{
    if (n == 0)
        return 3;
    if (n % 3)
        return n + mixed(n - 1);
    return n * mixed(n - 1);
}
/* the call writes what is added */
NI int counted(int n)
{
    if (!n)
        return calls = 5;
    int below = counted(n - 1);
    calls *= 2;
    return below + calls;
}
/* a return of more than 32 bits, beside a sum of 32 */
NI unsigned long long wide(unsigned long n)
{
    if (n & 1)
        return 0x123456789abcdeffull;
    return (unsigned)(7 + (unsigned)wide(n >> 1));
}
NI long difference(long n) { return n ? n - difference(n - 1) : 0; }
NI int deep(int n) { return n ? (n & 1) + deep(n - 1) : 0; }
NI short narrow(int n) { return n ? (short)(n * 1000 + narrow(n - 1)) : 0; }
NI int ackermann(int m, int n)
{
    if (m == 0)
        return n + 1;
    if (n == 0)
        return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}

#ifdef __wasm__ /* (at -O0 the calls of 1 << 16 do not fit node's stack) */
#define DEEP (2 * deep(1 << 15))
#else
#define DEEP deep(1 << 16)
#endif
int main(void)
{
    struct node nodes[8];

    for (int i = 0; i < 8; i++) {
        nodes[i].next = i < 7 ? &nodes[i + 1] : 0;
        nodes[i].value = 0x1000 | (i << 4) | (i == 3);
    }
    printf("%lu %d %d\n", fib(20), factorial(10), length(nodes));
    printf("%u\n", (unsigned)factorial(12));
    printf("%x %lx\n", all_bits(nodes), common_bits(nodes));
    printf("%u %d\n", mixed(10), counted(6));
    printf("%llx %llx\n", wide(1), wide(6));
    printf("%ld %d %d\n", difference(9), DEEP, narrow(50));
    printf("%d\n", ackermann(2, 6));
    return 0;
}
