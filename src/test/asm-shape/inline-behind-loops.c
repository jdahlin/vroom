/* What comes behind loops with several exits runs once: a call there is no hot one, whose callee may be twice as
 * large, and one on an error path stays cold.  A call of a function that does not return is never a copy.
 *
 * Why: each way out of a loop counted as often as the loop was entered, so that behind four loops with four exits
 * each a block ran 256 times.  CPython's codegen_function was 43 KB for clang's 4, of copies of compiler_unit_free.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * COUNT: behind: call.*middling: 1
 * TEXT: fails: call.*die
 */
extern void one(int), two(int);
long total;
static void middling(int x)
{
    one(x);
    two(x + 1);
    total += x * 3;
    one(x ^ 5);
    two(x * 7);
    total ^= x;
    one(x - 9);
    two(x | 11);
    total -= x * 13;
    one(x * 15);
    two(x - 17);
    total ^= x * 19;
    if (x > 21)
        one(x * 23);
    two(x ^ 25);
    total += x;
}
int behind(const char *s, int n)
{
    int at = 0;

    for (; at < n; at++)
        if (s[at] == 1 || s[at] == 2 || s[at] == 3)
            break;
    for (; at < n; at++)
        if (s[at] == 4 || s[at] == 5 || s[at] == 6)
            break;
    for (; at < n; at++)
        if (s[at] == 7 || s[at] == 8 || s[at] == 9)
            break;
    for (; at < n; at++)
        if (s[at] == 10 || s[at] == 11 || s[at] == 12)
            break;
    middling(at);
    return at;
}
void other(void) { middling(1), middling(2); }
extern void say(const char *, int);
__attribute__((noreturn)) void die(const char *s)
{
    say(s, 1);
    __builtin_exit(1);
}
int fails(int x)
{
    if (x < 0)
        die("negative");
    return x + 1;
}
