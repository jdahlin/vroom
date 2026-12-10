// The cleanup attribute on a named return object runs before the object is
// returned, and a read of an _Atomic bool.
extern "C" int printf(const char *, ...);

struct Four {
    int a, b, c, d;
};
struct Large {
    long v[6];
};

void clean(Four *p)
{
    printf("clean %d %d\n", p->a, p->d);
    p->a = 90;
    p->d = 93;
}

void clean_large(Large *p) { p->v[5] += 100; }

__attribute__((noinline)) Four make()
{
    Four __attribute__((cleanup(clean))) n;
    n = {42, 43, 44, 45};
    return n;
}

__attribute__((noinline)) Large make_large()
{
    Large __attribute__((cleanup(clean_large))) n = {{1, 2, 3, 4, 5, 6}};
    return n;
}

__attribute__((noinline)) int flag(_Atomic bool *p) { return *p || !*p ? *p : 2; }

int main()
{
    Four f = make();
    _Atomic bool on = true, off = false;
    printf("%d %d %d %d %ld %d %d\n", f.a, f.b, f.c, f.d, make_large().v[5],
           flag(&on), flag(&off));
}
