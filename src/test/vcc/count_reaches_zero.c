/* A count in memory that has just reached zero: the way for it stands behind the rest (vir/pass/unlikely-arms.cpp), and
   does what it did. */
int printf(const char *, ...);

__attribute__((noinline)) static int released(int count, int value)
{
    volatile int left = count, result = value;

    if (--left == 0) {
        result = result * 7 + 1;
        result = result ^ count;
    }
    return result + left;
}

int main(void)
{
    for (int count = -1; count < 4; count++)
        printf("%d %d\n", released(count, 5), released(count, -9));
    return 0;
}
