/* A global is a memory operand of the instruction that adds to it, compares it or tests it.
 *
 * Why: only addresses in registers were folded, so `sum += x` was a load, an addition and a store
 * (Misc/evalloop).  An immediate behind a symbol(%rip) has a byte.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: add: addl\t%edi, sum\(%rip\)
 * TEXT: compare: cmpl\t(%edi, sum\(%rip\)|sum\(%rip\), %edi)
 * TEXT: is_five: cmpl\t\$5, sum\(%rip\)
 * keep, never: an immediate that does not fit the byte is still compared right
 * TEXT: is_large: 100000
 */
static int sum;
void set(int x)
{
    sum = x;
}
void add(int x)
{
    sum += x;
}
int compare(int x)
{
    if (sum < x)
        return 7;
    return x;
}
int is_five(int x)
{
    if (sum == 5)
        return 7;
    return x;
}
int is_large(int x)
{
    if (sum == 100000)
        return 7;
    return x;
}
