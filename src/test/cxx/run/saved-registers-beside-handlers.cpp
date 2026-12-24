/* cxx-run-flags: -fexceptions */
// Functions with exception tables whose calls were all inlined, and more values than there are
// caller-saved registers: the callee-saved ones are saved in a frame of the function's own.  The
// saves went below the caller's %rbp, and the return found the wrong address.
typedef unsigned long long Word;

static int cleaned;

struct Cleanup {
    int amount;
    ~Cleanup() { cleaned += amount; }
};

static Word square(Word x)
{
    if (x == 0)
        throw 1;
    return x * x;
}

__attribute__((noinline)) Word handler(Word a, Word b, Word c, Word d, Word e, Word f)
{
    Word g = a * b, h = c * d, i = e * f, j = a ^ c, k = b ^ d;
    try {
        g += square(5);
    } catch (...) {
        g = 1;
    }
    return (g ^ h) + (h ^ i) * (i ^ j) + (j ^ k) * (g + k) + a + b + c + d + e + f;
}

__attribute__((noinline)) Word cleanup(Word a, Word b, Word c, Word d, Word e, Word f)
{
    Word g = a * b, h = c * d, i = e * f, j = a ^ c, k = b ^ d;
    {
        Cleanup guard{3};
        g += square(5);
    }
    return (g ^ h) + (h ^ i) * (i ^ j) + (j ^ k) * (g + k) + a + b + c + d + e + f;
}

// (and one that does throw)
__attribute__((noinline)) Word thrown(Word a, Word b, Word c, Word d, Word e, Word f)
{
    Word g = a * b, h = c * d, i = e * f, j = a ^ c, k = b ^ d;
    try {
        Cleanup guard{5};
        g += square(a - 1);
    } catch (int x) {
        g = static_cast<Word>(x);
    }
    return (g ^ h) + (h ^ i) * (i ^ j) + (j ^ k) * (g + k) + a + b + c + d + e + f;
}

static Word expected(Word g)
{
    const Word a = 1, b = 2, c = 3, d = 4, e = 5, f = 6;
    const Word h = c * d, i = e * f, j = a ^ c, k = b ^ d;
    return (g ^ h) + (h ^ i) * (i ^ j) + (j ^ k) * (g + k) + a + b + c + d + e + f;
}

int main()
{
    // (values of main's own, in registers and in its frame, across the calls)
    volatile Word seed = 7;
    Word own[4] = {seed, seed + 1, seed + 2, seed + 3};
    const Word sum = seed * 9;
    if (handler(1, 2, 3, 4, 5, 6) != expected(27))
        return 1;
    if (cleanup(1, 2, 3, 4, 5, 6) != expected(27) || cleaned != 3)
        return 2;
    if (thrown(1, 2, 3, 4, 5, 6) != expected(1) || cleaned != 8)
        return 3;
    if (own[0] + own[1] + own[2] + own[3] != 34 || sum != 63 || seed != 7)
        return 4;
    return 0;
}
