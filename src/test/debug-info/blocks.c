/* bench/debug-values.py: two blocks' variables of one name are told apart */
static int total;

__attribute__((noinline)) static int work(int n)
{
    int outer = n;

    {
        int same = outer + 1;
        total += same;
    }
    for (int i = 0; i < 3; i++) {
        long same = i * 100;
        if (i == 2) {
            int inner = (int)same + 7;
            total += inner; /* STOP */
        }
    }
    {
        int same = 5;
        total += same;
    }
    return total + outer;
}

int main(void)
{
    return work(10) == 0;
}
/* PRINT outer same inner i n */
