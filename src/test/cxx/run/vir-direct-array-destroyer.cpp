/* cxx-run-vflags: -fvir-cxx=only */
/* a static array's elements destroyed at exit, the last first */
extern "C" int printf(const char *, ...);

struct N {
    int n;
    N() : n(0)
    {
        static int k;
        n = ++k;
    }
    ~N()
    {
        printf("~N %d\n", n);
    }
};

N flat[3];
N square[2][2];

int main()
{
    printf("%d %d\n", flat[2].n, square[1][1].n);
    return 0;
}
