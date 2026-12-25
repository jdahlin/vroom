/* Loops whose variables trade places each round, more of them than there are registers to spare: the
   moves of the edge back are cycles of three, of two and of all. */
using Word = unsigned long long;

[[gnu::noinline]] static Word three(int n, const Word *p)
{
    Word a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8],
         j = p[9], k = p[10], l = p[11];
    for (int r = 0; r < n; r++) {
        Word t = a;
        a = b;
        b = c;
        c = t;
        t = d;
        d = e;
        e = f;
        f = t;
        t = g;
        g = h;
        h = t;
        l += a * 3 + d * 5 + g * 7 + i + j + k;
    }
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + l;
}

[[gnu::noinline]] static Word all(int n, const Word *p)
{
    Word a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8],
         j = p[9], k = p[10], s = 0;
    for (int r = 0; r < n; r++) {
        Word t = a;
        a = b;
        b = c;
        c = d;
        d = e;
        e = f;
        f = g;
        g = h;
        h = i;
        i = j;
        j = k;
        k = t;
        s = s * 31 + a;
    }
    return s + a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k;
}

[[gnu::noinline]] static double floats(int n, const double *p)
{
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], s = 0;
    for (int r = 0; r < n; r++) {
        double t = a;
        a = b;
        b = c;
        c = t;
        t = d;
        d = e;
        e = t;
        s += a * d;
    }
    return s + a + 2 * b + 4 * c + 8 * d + 16 * e;
}

/* the same by an array, which has no register to mix up */
static Word three_expected(int n, Word (&v)[12])
{
    for (int r = 0; r < n; r++) {
        for (int s = 0; s < 6; s += 3) {
            const Word t = v[s];
            v[s] = v[s + 1];
            v[s + 1] = v[s + 2];
            v[s + 2] = t;
        }
        const Word t = v[6];
        v[6] = v[7];
        v[7] = t;
        v[11] += v[0] * 3 + v[3] * 5 + v[6] * 7 + v[8] + v[9] + v[10];
    }
    Word sum = v[11];
    for (int k = 0; k < 11; k++)
        sum += static_cast<Word>(k + 1) * v[k];
    return sum;
}

static Word all_expected(int n, const Word *p)
{
    Word s = 0, sum = 0;
    for (int r = 1; r <= n; r++)
        s = s * 31 + p[r % 11];
    for (int k = 0; k < 11; k++)
        sum += static_cast<Word>(k + 1) * p[(k + n) % 11];
    return s + sum;
}

int main()
{
    const Word p[12] = {3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8};
    const double q[5] = {1, 2, 3, 5, 7};
    for (int n = 0; n < 14; n++) {
        Word v[12];
        for (int k = 0; k < 12; k++)
            v[k] = p[k];
        if (three(n, p) != three_expected(n, v))
            return 1;
        if (all(n, p) != all_expected(n, p))
            return 2;
    }
    /* 0 rounds; 1: (2 3 1)(7 5), s = 14; 4: s = 14 + 15 + 7 + 10 */
    if (floats(0, q) != 1 + 4 + 12 + 40 + 112 || floats(1, q) != 14 + 2 + 6 + 4 + 56 + 80 ||
        floats(4, q) != 46 + 2 + 6 + 4 + 40 + 112)
        return 3;
    return 0;
}
