/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: the numbering of __cxx_global_var_init */
/* thread_local variables with dynamic initialization: the wrapper, __tls_init
   once, an inline variable under its own guard
   (a destructor needs __cxa_thread_atexit, which the test run time has
   not) */
extern "C" int printf(const char *, ...);

[[gnu::noinline]] static int next()
{
    static int k;
    return ++k;
}

struct N {
    int n;
    N(int n) : n(n)
    {
        printf("N %d\n", n);
    }
};

thread_local int scalar = next();
thread_local N object(next());
inline thread_local int shared = scalar + 100;
extern thread_local int later;
int use_later()
{
    return later;
}
thread_local int later = next() + 200;

int main()
{
    int a = scalar, b = object.n, c = shared, d = use_later();
    printf("%d %d %d %d %d\n", a, b, c, d, scalar + shared);
    return 0;
}
