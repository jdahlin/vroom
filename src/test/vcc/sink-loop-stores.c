/* What a loop stores in a variable each round is stored behind it: every way out has to do so, and
   the variable is read by who may read it meanwhile. */
extern void abort(void);
static long last = 42;
static int J, seen;
static double sums[2] = {1, 2};
static unsigned char byte = 250;
static short half = 7;

__attribute__((noinline)) long next(int n)
{
    long x = 0;

    while (n--) {
        last = (last * 3877 + 29573) % 139968;
        x ^= last;
    }
    return x;
}

/* two ways out, one of them past the loop too */
__attribute__((noinline)) int find(const int *a, int n, int k)
{
    int i = 0;

    if (n <= 0)
        goto out;
    do {
        J = J + a[i];
        if (a[i] == k)
            goto out;
        if (a[i] == 99)
            return -1;
    } while (++i < n);
    J += 1000;
out:
    return i;
}

__attribute__((noinline)) void nest(int n, int m)
{
    for (int i = 0; i < n; i++) {
        sums[0] += i;
        for (int j = 0; j < m; j++)
            sums[1] = sums[1] + sums[0];
    }
}

__attribute__((noinline)) void narrow(int n)
{
    for (int i = 0; i < n; i++) {
        byte = byte + 3;
        half = half * 5 - byte;
    }
}

/* p may be J, or not */
__attribute__((noinline)) int aliased(int *p, int n)
{
    int x = 0;

    for (int i = 0; i < n; i++) {
        J = i;
        *p = 5;
        x += J;
    }
    return x;
}

__attribute__((noinline)) void look(void)
{
    seen = seen * 10 + J;
}

__attribute__((noinline)) void called(int n)
{
    for (int i = 0; i < n; i++) {
        J = i + 1;
        look();
    }
}

__attribute__((noinline)) int unsized(unsigned n, unsigned d, unsigned *rest)
{
    *rest = n % d;
    return n / d;
}

__attribute__((noinline)) long digits(long n)
{
    long x = 0;

    for (; n; n /= 10)
        x = x * 16 + n % 10;
    return x;
}

int main(void)
{
    const int a[] = {1, 2, 3, 99, 5};
    long l = 42, x = 0;
    unsigned rest = 0;
    int other = 0;

    for (volatile int i = 0; i < 10; i++) {
        l = (l * 3877 + 29573) % 139968;
        x ^= l;
    }
    if (next(0) != 0 || last != 42 || next(10) != x || last != l)
        abort();
    if (find(a, 0, 1) != 0 || J != 0)
        abort();
    if (find(a, 3, 7) != 3 || J != 1006)
        abort();
    if (find(a, 5, 3) != 2 || J != 1012)
        abort();
    if (find(a, 5, 5) != -1 || J != 1117)
        abort();
    nest(0, 5);
    nest(3, 0);
    if (sums[0] != 4 || sums[1] != 2)
        abort();
    nest(2, 2);
    if (sums[0] != 5 || sums[1] != 20)
        abort();
    narrow(4);
    if (byte != 6 || half != -27271)
        abort();
    if (aliased(&J, 4) != 20 || aliased(&other, 4) != 6 || J != 3)
        abort();
    called(4);
    if (seen != 1234)
        abort();
    if (unsized(4000000000u, 7, &rest) != 571428571 || rest != 3)
        abort();
    if (digits(9075) != 0x5709 || digits(-12) != -0x21)
        abort();
    return 0;
}
