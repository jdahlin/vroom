/* A loop with a short test is entered without a jump to it: the first test stands in front, of the
 * bound alone when the counter starts at 0 (testl), and the loop has one branch a round.
 *
 * Why: clang turns every loop round.  Ours compared a zeroed counter with the bound, jumped to the
 * test at the end, kept the arguments in new registers round the loop, and jumped over the jump of an
 * empty block to the return: up to six instructions more for each loop entered, which short loops
 * (Skia's runs, spans and region scans) pay all the time.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * the first test
 * TEXT: sum: \ttestq\t%rsi, %rsi\n\tj
 * TEXT: sum_unsigned: \ttestl\t%esi, %esi\n\tj(a|be)\t
 * no jump to the test, nor to the next instruction
 * WITHOUT: calls: jmp
 * TEXT: calls: \ttestl\t%e\w+, %e\w+\n\tj(g|le)
 * NO-TEXT: calls: \tcmpl\t%e\w+, %e\w+\n\tj\w+\t\S+\n\tjmp
 * a zero in front of an aligned loop is an xor
 * NO-TEXT: sum: movl\t\$0,
 * NO-TEXT: calls: movl\t\$0,
 * the arguments stay where they are round the loop, and behind it
 * NO-TEXT: fill: \tmovq\t%r
 * NO-TEXT: two: \tmovq\t%rdi, %r
 * the outer loop tests at its end too, once
 * MATCH: nest: \tjl\w*\t(.|\n)*\tjl\w*\t
 * WITHOUT: nest: jmp
 *
 * keep, never: a first value that is not a constant is compared with the bound
 * TEXT: from: \tcmpl\t%e\w+, %e\w+\n\tj
 */
extern "C" {
void use(int);
int sum(const int *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}
unsigned sum_unsigned(const unsigned *p, unsigned n)
{
    unsigned s = 0;
    for (unsigned i = 0; i < n; i++)
        s += p[i] * i;
    return s;
}
void calls(int n)
{
    for (int i = 0; i < n; i++)
        use(3);
}
void fill(int *p, int x, int count)
{
    while (count >= 4) {
        p[0] = x;
        p[2] = x;
        p += 4;
        count -= 4;
    }
}
void two(int *p, int x, int count)
{
    while (count >= 8) {
        p[0] = x;
        p[5] = x;
        p += 8;
        count -= 8;
    }
    while (count >= 2) {
        p[1] = x;
        p += 2;
        count -= 2;
    }
}
void nest(int *p, int w, int h)
{
    for (int y = 0; y < h; y++, p += 64)
        for (int x = 0; x < w; x++)
            p[x] += y;
}
void from(int i, int n)
{
    for (; i < n; i++)
        use(i);
}
}
