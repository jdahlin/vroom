// increment-sink: a sum moved behind a call that is its base's last use stays behind the call's projections (the allocator refused `proj` not following its call at -O3, x86-64)
struct R { long a, b; };
R __attribute__((noinline)) f(char *p) { R r = {p[0], p[1]}; return r; }
long g(char *p)
{
    char *q = p + 3;
    R r = f(p);
    return r.a + r.b + reinterpret_cast<long>(q);
}
int main()
{
    char s[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    return g(s) == 1 + 2 + reinterpret_cast<long>(s + 3) ? 0 : 1;
}
