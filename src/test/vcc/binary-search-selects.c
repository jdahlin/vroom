/* binary searches, whose two ends are chosen by selects that read the flags of one compare (arm64), and a compare that
 * more than its selects read */
#define NOINLINE __attribute__((noinline))

NOINLINE static unsigned find_double(const double *row, unsigned n, double u)
{
    unsigned lo = 0, hi = n - 1;
    while (lo < hi) {
        unsigned mid = lo + ((hi - lo) >> 1);
        if (row[mid] < u)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

NOINLINE static long find_int(const int *row, long n, int key)
{
    long lo = 0, hi = n;
    while (lo < hi) {
        long mid = (lo + hi) / 2;
        if (row[mid] <= key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

NOINLINE static int *find_pointer(int *first, int *last, int key)
{
    while (first < last) {
        int *middle = first + (last - first) / 2;
        if (*middle < key)
            first = middle + 1;
        else
            last = middle;
    }
    return first;
}

/* three selects, of each register class, and the condition itself */
NOINLINE static int chosen(int a, int b, long x, long y, double p, double q, long *to, double *d)
{
    int is_less = a < b;
    *to = is_less ? x : y;
    *d = is_less ? p : q;
    return (is_less ? a * 3 : b * 5) + is_less;
}

/* one select's value is the next one's operand */
NOINLINE static long nested(long a, long b, long x, long y)
{
    long first = a < b ? x : y;
    long second = a < b ? first + 1 : y;
    return a < b ? second : first;
}

int main(void)
{
    double row[100];
    int numbers[100];
    for (int i = 0; i < 100; i++)
        row[i] = i * 0.5, numbers[i] = i * 2;
    for (int i = 0; i < 99; i++) {
        if (find_double(row, 100, i * 0.5) != (unsigned)i || find_double(row, 100, i * 0.5 + 0.25) != (unsigned)i + 1)
            return 1;
        if (find_int(numbers, 100, i * 2) != i + 1 || find_int(numbers, 100, i * 2 - 1) != i)
            return 2;
        if (find_pointer(numbers, numbers + 100, i * 2) != numbers + i)
            return 3;
    }
    if (find_double(row, 100, __builtin_nan("")) != 0 || find_int(numbers, 0, 1) != 0)
        return 4;
    long to;
    double d;
    if (chosen(1, 2, 10, 20, 1.5, 2.5, &to, &d) != 4 || to != 10 || d != 1.5)
        return 5;
    if (chosen(2, 1, 10, 20, 1.5, 2.5, &to, &d) != 5 || to != 20 || d != 2.5)
        return 6;
    if (nested(1, 2, 7, 9) != 8 || nested(2, 1, 7, 9) != 9)
        return 7;
    return 0;
}
