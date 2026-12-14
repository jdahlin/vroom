// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _Z3runll
// the direct VIR builder: a result in two registers from a call with a
// landing pad, whose normal successor the loop's layout puts elsewhere

struct Pair {
    long first, second;
};

struct Floats {
    double first, second;
};

static long sum;
static int destroyed;

__attribute__((noinline)) Pair make(long i)
{
    return {i, i * 100 + 7};
}

__attribute__((noinline)) Floats halves(long i)
{
    return {i * 2.0, i * 4.0};
}

__attribute__((noinline)) void use(const Pair &p, const Floats &f)
{
    sum = sum * 31 + p.first + p.second + static_cast<long>(f.first + f.second);
}

struct Guard {
    ~Guard()
    {
        destroyed++;
    }
};

__attribute__((noinline)) void run(long n, long kept)
{
    Guard g;
    for (long i = 0; i < n; i++) {
        Pair a = make(i);
        use(a, halves(i + kept));
    }
    Pair b = make(n + kept);
    use(b, halves(kept));
}

int main()
{
    run(3, 40);
    long want = 0;
    for (long i = 0; i < 3; i++)
        want = want * 31 + i + (i * 100 + 7) + (i + 40) * 6;
    want = want * 31 + 43 + 4307 + 240;
    if (sum != want)
        return 1;
    return destroyed != 1;
}
