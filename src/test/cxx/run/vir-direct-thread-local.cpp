// The direct builder's thread-local variables: names of namespace-scope ones
// (with and without a wrapper) and block-scope ones, initialized once per
// thread and destroyed.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

__thread int plain = 3;
__thread long counted = 4;
int seeds = 0;
int seed() { return ++seeds * 10; }
static thread_local int dynamic = seed();
__thread int array[4] = {1, 2, 3, 4};

/* the runtime has none: the destruction is only recorded */
extern "C" int __cxa_thread_atexit(void (*)(void *), void *object, void *)
{
    printf("registered %d\n", *static_cast<int *>(object));
    return 0;
}

struct Noisy {
    int v;
    Noisy(int x) : v(x) { printf("made %d\n", v); }
    ~Noisy() {}
};

int next()
{
    static thread_local int calls = seed();
    static __thread int fixed = 100;
    static thread_local Noisy noisy(5);
    return ++calls + ++fixed + noisy.v;
}

int main()
{
    plain += 2;
    counted *= 3;
    array[2] += plain;
    int *p = &plain;
    printf("%d %ld %d %d %d\n", *p, counted, dynamic, array[2], seeds);
    int first = next();
    int second = next();
    printf("%d %d %d\n", first, second, seeds);
}
