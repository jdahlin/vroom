/* [ext:gnu_attributes] cleanup: among the destructors of the scope, in the
   reverse order of the declarations, on every way out of the scope */
extern "C" int printf(const char *, ...);

struct Pair {
    int a, b;
};
struct Named {
    int v;
    ~Named() { printf("drop %d\n", v); }
};
static void note(Pair *p) noexcept { printf("note %d %d\n", p->a, p->b++); }
static void number(int *p) noexcept { printf("number %d\n", *p); }
static void pointee(int **p) noexcept
{
    printf("pointee %d\n", **p);
}

static int leave(int n)
{
    Named a = {n};
    __attribute__((cleanup(note))) Pair p = {n, 9};
    __attribute__((cleanup(number))) int b = n + 1;
    int target = n + 2;
    __attribute__((cleanup(pointee))) int *c = &target;
    for (int i = 0; i < 3; i++) {
        __attribute__((cleanup(number))) int each = i;
        if (i == 0)
            continue;
        if (i == 1 && n)
            break;
    }
    if (n)
        return b + *c + a.v;
    b = 40;
    return b;
}

int main()
{
    int x = leave(0);
    int y = leave(5);
    printf("%d %d\n", x, y);
    return 0;
}
