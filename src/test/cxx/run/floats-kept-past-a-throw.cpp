/* cxx-run-flags: -fexceptions */
// Doubles that live across calls are what they were after an exception has gone through functions that used the same
// registers, in a handler, behind it and behind a cleanup.
//
// Why: arm64 keeps them in d8 to d15, which the unwinder restores by the frame's unwind information.
extern "C" int printf(const char *, ...);

__attribute__((noinline)) double value(int i) { return i * 1.25; }

__attribute__((noinline)) double deep(int n, double a, double b, double c)
{
    double x = value(n), y = value(n + 1), z = value(n + 2), w = value(n + 3);
    double sum = 0;
    for (int i = 0; i < 3; i++)
        sum += (x + a) * value(i) - (y + b) * value(i + 1) + (z + c) * w;
    if (n == 0)
        throw 7;
    return deep(n - 1, x, y, z) + sum + x * y - z * w + a * b * c;
}

struct Counted {
    double *at, add;
    ~Counted() { *at += add; }
};

__attribute__((noinline)) double with_cleanup(int n, double *out)
{
    double p = value(n), q = value(n + 5);
    Counted c{out, p * q};
    return deep(n, p, q, p + q) + p - q;
}

__attribute__((noinline)) double caller(int n)
{
    double a = value(n), b = value(n + 1), c = value(n + 2), d = value(n + 3), e = value(n + 4), cleaned = 0;
    float f = static_cast<float>(value(n + 5));
    for (int i = 0; i < 3; i++) {
        try {
            a += with_cleanup(n + i, &cleaned);
        } catch (int k) {
            b += k * c + d * value(i) + e;
            f += static_cast<float>(d);
        }
        c += b + cleaned * value(1);
    }
    return a + b * 2 + c * 3 + d * 5 + e * 7 + f + cleaned;
}

int main()
{
    printf("%.10g %.10g\n", caller(1), caller(4));
    return 0;
}
