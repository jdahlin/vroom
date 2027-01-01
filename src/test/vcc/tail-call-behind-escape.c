/* A callee that reads a caller's variable through an address that was let out earlier: the call is no jump, which would
   give its memory to the callee.  The address goes out on one way of a branch, in an earlier round of a loop, through a
   variable that holds it, and as the frame's; on the other ways the same calls are jumps. */
#define NI __attribute__((noinline))

static long *volatile known;

NI void keep(long *p) { known = p; }
NI int read_known(long fallback)
{
    volatile long over[24];
    for (int i = 0; i < 24; i++)
        over[i] = -1;
    return (int)((known ? *known : fallback) + over[3] + 1);
}
NI int on_one_way(int out, long n)
{
    long kept = n;
    if (out)
        keep(&kept);
    return read_known(n + 1);
}
NI int in_a_round(int rounds, long n)
{
    long kept[2] = {n, n * 2};
    for (;;) {
        if (rounds-- == 0)
            return read_known(n + 1);
        keep(&kept[1]);
    }
}
NI int through_a_variable(int out, long n)
{
    long kept = n;
    long *volatile holder = &kept;
    if (out)
        keep(holder);
    return read_known(n + 1);
}
NI int returned_early(int out, long n)
{
    long kept = n;
    if (!out)
        return read_known(n + 1);
    keep(&kept);
    kept += 5;
    return read_known(n + 1);
}

int main(void)
{
    known = 0;
    if (on_one_way(0, 40) != 41 || in_a_round(0, 40) != 41 ||
        through_a_variable(0, 40) != 41 || returned_early(0, 40) != 41)
        return 1;
    if (on_one_way(1, 50) != 50)
        return 2;
    if (in_a_round(1, 50) != 100 || in_a_round(3, 50) != 100)
        return 3;
    if (through_a_variable(1, 50) != 50)
        return 4;
    if (returned_early(1, 50) != 55)
        return 5;
    return 0;
}
