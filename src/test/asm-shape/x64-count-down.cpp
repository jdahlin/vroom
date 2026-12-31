/* A counter that only its loop's test reads counts down to zero, and the step's flags are the test
 * (vir/pass/count-down.cpp); a value that one way out of a branch reads is made on that way
 * (vir/pass/branch-sink.cpp).
 *
 * Why: Skia's benchmarks of memset ran 16 instructions a round and clang's 12.  The loop compared
 * its counter with a bound that took a saved register, and the function it calls converted its
 * count for the string instruction in front of the test for a short one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20
 * MATCH: repeat: \t(addl\s+\$-1|subl\s+\$1|decl\s*), %\w+\n\tjne
 * NO-MATCH: repeat: cmpl|%r12
 * MATCH: between: \tsubl\s+%e\w+, %e\w+
 * MATCH: between: \t(addl\s+\$-1|subl\s+\$1|decl\s*), %\w+\n\tjne
 * MATCH: fill: \tcmpl[^?]*\tjb\t[^?]*\tmovslq
 * Never: the counter is an argument in each round.
 * MATCH: numbered: \tcmpl
 * NO-MATCH: numbered: addl\s+\$-1|decl
 * Never: the loop has a round whatever n is.
 * MATCH: once_or_more: \tcmpl
 */
extern "C" {
void work(void *p);
void work_on(int i);
extern void (*shorter)(unsigned *, unsigned, int);
void repeat(void *p, int n)
{
    for (int i = 0; i < n; i++)
        work(p);
}
void between(void *p, int from, int to)
{
    for (int i = from; i < to; i++)
        work(p);
}
void numbered(int n)
{
    for (int i = 0; i < n; i++)
        work_on(i);
}
void once_or_more(void *p, int n)
{
    int i = 0;
    do
        work(p);
    while (++i < n);
}
void fill(unsigned *to, unsigned value, int count)
{
    if ((unsigned)count < 256)
        return shorter(to, value, count);
    unsigned long n = count;
    asm volatile("rep; stosl" : "+D"(to), "+c"(n) : "a"(value) : "memory");
}
}
