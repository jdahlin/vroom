// [expr.new]/13 leaves an allocation out together with its deallocation: not one of the two, when
// only the program's operator new is inlined.
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *) noexcept;
int news, deletes;
void *operator new(__SIZE_TYPE__ n)
{
    news++;
    void *p = malloc(n);
    if (!p)
        __builtin_abort();
    return p;
}
[[gnu::noinline]] void operator delete(void *p) noexcept
{
    deletes++;
    free(p);
}
[[gnu::noinline]] void operator delete(void *p, __SIZE_TYPE__) noexcept
{
    deletes++;
    free(p);
}
struct S {
    int a, b;
    S(int x) : a(x), b(x) {}
};
void run(int n)
{
    for (int i = 0; i < n; i++) {
        S *s = new S(i);
        s->b = 3;
        delete s;
    }
}
int main(int argc, char **)
{
    run(argc);
    S *s = new S(3);
    delete s;
    return news != 2 || deletes != 2;
}
