// Loops over arrays of a few elements, counted by a pointer: unrolled in full from -O1
// (vir/pass/unroll.cpp).  Empty ranges, early exits, nested ones, and pointers read afterwards.
struct Four {
    short v[4];
    int after;
};

static int table[] = {3, 5, 9, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61};

__attribute__((noinline)) int sum(const Four &f)
{
    int s = 0;
    for (short x : f.v)
        s = s * 10 + x;
    return s;
}

__attribute__((noinline)) int find(const int (&a)[5], int key)
{
    for (const int &x : a)
        if (x == key)
            return static_cast<int>(&x - a);
    return -1;
}

__attribute__((noinline)) int backwards(const int *p)
{
    int s = 0;
    const int *q = p + 3;
    while (q != p)
        s = s * 10 + *--q;
    return s + (q == p);
}

__attribute__((noinline)) int none(const int *p)
{
    int s = 7;
    for (const int *q = p; q != p; ++q)
        s += *q;
    return s;
}

__attribute__((noinline)) int seventeen()
{
    int s = 0;
    for (int x : table)
        s += x;
    return s;
}

__attribute__((noinline)) int nested(int x)
{
    int m[3][3];
    int k = 0;
    for (auto &row : m)
        for (int &e : row)
            e = x + k++;
    int s = 0;
    for (auto &row : m) {
        for (int e : row) {
            if (e == x + 4)
                break;
            s = s * 3 + e;
        }
    }
    return s;
}

int main()
{
    const Four f = {{1, 2, 3, 4}, 9};
    const int a[5] = {4, 8, 15, 16, 23};
    if (sum(f) != 1234)
        return 1;
    for (int i = 0; i < 5; i++)
        if (find(a, a[i]) != i)
            return 2;
    if (find(a, 5) != -1)
        return 3;
    if (backwards(a) != 1500 + 80 + 4 + 1)
        return 4;
    if (none(a) != 7)
        return 5;
    if (seventeen() != 501 || table[16] != 61)
        return 6;
    /* 1 2 3 | 4 | 7 8 9, in base 3 */
    int want = 0;
    const int digits[] = {1, 2, 3, 4, 7, 8, 9};
    for (int d : digits)
        want = want * 3 + d;
    if (nested(1) != want)
        return 7;
    return 0;
}
