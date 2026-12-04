/* More than 4096 declarations of objects with destructors in one function, each its own cleanup in the
   exception table: the objects live at the throw are destroyed, innermost first, [except.ctor]/2, and
   the handler catches, [except.handle]/1.  (Here, not in run/: it needs the host's unwinder.) */
extern "C" int printf(const char *, ...);

static int live, destroyed, order_errors;

struct guard {
    int depth;
    guard(int d) : depth(d) { ++live; }
    ~guard()
    {
        /* the innermost first: the one destroyed is the last made still live */
        if (depth != live)
            ++order_errors;
        --live, ++destroyed;
    }
};

__attribute__((noinline)) static void step(int &n, int stop)
{
    if (++n == stop)
        throw n;
}

#define S                                                                      \
    {                                                                          \
        guard g(live + 1);                                                     \
        step(n, stop);                                                         \
    }
#define S8 S S S S S S S S
#define S64 S8 S8 S8 S8 S8 S8 S8 S8
#define S512 S64 S64 S64 S64 S64 S64 S64 S64
#define S4096 S512 S512 S512 S512 S512 S512 S512 S512

static int run(int stop)
{
    int n = 0, got = 0;
    guard outer(live + 1);

    try {
        guard inner(live + 1);

        S4096 S64
    } catch (int v) {
        got = v;
    }
    return got;
}

int main()
{
    int const stops[] = {1, 4096, 4097, 4150};

    for (int stop : stops) {
        int got = run(stop);

        printf("%d %d %d %d\n", stop, got, live, order_errors);
        if (got != stop || live != 0 || order_errors != 0)
            return 1;
    }
    /* each run: the guard of every scope it entered (stop of them), inner and outer */
    return destroyed != 1 + 4096 + 4097 + 4150 + 4 * 2;
}
