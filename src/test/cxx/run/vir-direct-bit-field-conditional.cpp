// A conditional whose operands are bit-fields of different places, read.
extern "C" int printf(const char *, ...);

struct F {
    unsigned a : 2, b : 5, c : 9;
    int d : 4;
    int plain;
};

__attribute__((noinline)) unsigned pick(F *p, int x, int y)
{
    return x ? (y ? p->a : p->b) : p->c;
}

__attribute__((noinline)) int mixed(F *p, int x)
{
    return x ? p->d : p->plain;
}

int main()
{
    F f = {3, 17, 300, -5, 1000};
    printf("%u %u %u %d %d\n", pick(&f, 1, 1), pick(&f, 1, 0), pick(&f, 0, 0),
           mixed(&f, 1), mixed(&f, 0));
}
