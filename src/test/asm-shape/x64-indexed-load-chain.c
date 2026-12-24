/* A chain of elements added up: every load but the first is the memory operand of its addition,
 * though the allocator gave the last load the register of the index.
 *
 * Why: llvm-test-suite Adobe-C++/loop_unroll's unrolled sums, 3.0 -> 2.1 instructions per element
 * at -O1 against clang's 1.75.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: rounds: addl\t28\(%rdi,%r\w+,[14]\), %\w+
 * NO-TEXT: rounds: movl\t(8|12|16|20|24)\(%rdi,%r\w+,[14]\), %\w+
 */
extern int iterations;
extern double sink;

static inline int hash(int x)
{
    return x * 914237 + 17;
}

void rounds(const int *p, int count)
{
    for (int i = 0; i < iterations; ++i) {
        int r = 0, n = 0;

        for (; n < count - 7; n += 8) {
            r += hash(p[n]);
            r += hash(p[n + 1]);
            r += hash(p[n + 2]);
            r += hash(p[n + 3]);
            r += hash(p[n + 4]);
            r += hash(p[n + 5]);
            r += hash(p[n + 6]);
            r += hash(p[n + 7]);
        }
        for (; n < count; ++n)
            r += hash(p[n]);
        sink += r;
    }
}
