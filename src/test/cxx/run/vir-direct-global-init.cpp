/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: the numbering of __cxx_global_var_init */
/* dynamic initialization of namespace-scope variables: scalars, objects,
   references, destructors registered, inline variables, init_priority */
extern "C" int printf(const char *, ...);

struct N {
    int n;
    N(int n) : n(n)
    {
        printf("N %d\n", n);
    }
    ~N()
    {
        printf("~N %d\n", n);
    }
};
struct Z {
    int z = 7;
    ~Z()
    {
        printf("~Z %d\n", z);
    }
};

[[gnu::noinline]] static int next()
{
    static int k;
    return ++k;
}

int scalar = next();
N object(next());
const N &bound = N(next());
int &reference = scalar;
inline int shared{scalar + 100};
Z constant;
__attribute__((init_priority(200))) N early(100);

int main()
{
    printf("%d %d %d %d %d %d\n", scalar, object.n, bound.n, reference,
           shared > 0, constant.z);
    return 0;
}
