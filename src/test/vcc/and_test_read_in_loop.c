//% test run
//% requires arch=x86_64
/* A masked value made in front of a loop and read by the loop's branch alone: one read in the
   source, one each round.  The asm goto's two ways on give the block with the `and` a copy that
   falls into the loop's branch; making the `and` a test there left the register unwritten that
   the next round tests (-O1 and up). */
int printf(const char *, ...);

long added, copied, seen, state;

__attribute__((noinline)) long rounds(long step, long n)
{
    short last = seen = step * 9;
    long sum = 0;

    for (long i = 0; i < n; i++) {
        state = state ^ 15;
        sum = sum ^ seen;
        __asm__ goto("movq %q[in], %q[copy]\n\taddq %q[in], %q[sum]\n\t"
                     "testl $1, %k[sum]\n\tjnz %l[odd]\n\t"
                     : [sum] "=&r"(added), [copy] "=&r"(copied)
                     : [in] "r"(state)
                     : "cc"
                     : odd);
    odd:
        last = copied;
        for (int k = 0; k < 2; k++)
            if (sum & 36028797018963968) {
                __asm__("" : : "m"(seen));
                state = 0;
            }
    }
    return last;
}

int main(void)
{
    /* (state: 15 and cleared; 15 and kept, the mask's bit is off; 0) */
    printf("%ld", rounds(14731774781087473, 3));
    printf(" %ld\n", state);
    return 0;
}
