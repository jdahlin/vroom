/* cxx-run-vflags: -fvir-cxx=only -fvir-verify */
/* [except.ctor]/3: when an element's destructor throws, the elements before
   it are destroyed, and the objects made before the array; an array of
   static storage with such elements is destroyed without throwing here */
extern "C" int printf(const char *, ...);

static int order[16], n;

struct T {
    int id;
    bool throws;
    T(int i, bool t = false) : id(i), throws(t) {}
    ~T() noexcept(false)
    {
        order[n++] = id;
        if (throws)
            throw id;
    }
};

struct Quiet {
    int v = 5;
    ~Quiet() noexcept(false) {}
};
Quiet quiet[3];

__attribute__((noinline)) static void leave()
{
    T before(1);
    T a[3] = {{2}, {3, true}, {4}};
}

int main()
{
    int got = 0;
    try {
        leave();
    } catch (int id) {
        got = id;
    }
    static const int expected[] = {4, 3, 2, 1};
    int wrong = got != 3 || n != 4;
    for (int i = 0; i < 4; i++)
        wrong += order[i] != expected[i];
    printf("%d mismatches\n", wrong);
    return wrong;
}
