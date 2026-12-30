/* [ext:gnu_labels_as_values] What lives from one label to another keeps its value over a computed goto: more
   values than there are registers, integers and floating point, some changed on the way, some passed over a
   call, and a label that both a computed goto and an ordinary one reach. */
extern "C" int printf(const char *, ...);

static int calls;

[[gnu::noinline]] static long note(long x)
{
    calls++;
    return x * 3 + calls;
}

[[gnu::noinline]] static double run(const unsigned char *code, long a, long b,
                                    long c, long d, long e, long f, double x,
                                    double y)
{
    static const void *const labels[] = {&&mix,  &&call, &&scale,
                                         &&jump, &&turn, &&halt};
    long g = a ^ b, h = c - d, i = e * f, j = a + f, k = b * c;
    double z = x * y;

#define NEXT goto *labels[*code++]
    NEXT;
mix:
    a += g;
    b ^= h;
    c -= i;
    d += j;
    NEXT;
call:
    e = note(a + k);
    x += static_cast<double>(e & 15);
    NEXT;
scale:
    y = y * 0.5 + z;
    f++;
    if (f & 1)
        goto call;
    NEXT;
jump:
    if (--h & 3) {
        code += *code;
        NEXT;
    }
    code++;
    goto mix;
turn: {
    const long t = g;
    g = i;
    i = j;
    j = k;
    k = t;
    const double w = x;
    x = z;
    z = w;
}
    NEXT;
halt:
    printf("%ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %g %g %g\n", a, b, c, d,
           e, f, g, h, i, j, k, x, y, z);
    return x + y + z;
}

int main()
{
    static const unsigned char first[] = {0, 1, 2, 3, 1, 5, 4, 0, 2, 4, 1, 5};
    static const unsigned char second[] = {4, 4, 4, 2, 2, 2, 0, 3, 0, 0, 1, 5};
    static const unsigned char third[] = {5};
    double sum = 0;

    for (long n = 0; n < 6; n++) {
        sum += run(first, n, 2, 3, 4 + n, 5, 6, 1.5, 2.5);
        sum += run(second, 7, n, 9, 10, 11 - n, 12, 0.25, 8);
        sum += run(third, 1, 2, 3, 4, 5, 6 + n, 7, 8);
    }
    printf("%g %d\n", sum, calls);
    return 0;
}
