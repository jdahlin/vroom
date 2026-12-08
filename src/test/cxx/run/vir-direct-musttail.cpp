// The direct builder's musttail returns: recursion deep enough to overflow
// the stack unless every call is a jump.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

long count(long n, long total)
{
    if (!n)
        return total;
    [[clang::musttail]] return count(n - 1, total + 1);
}
void walk(long n, long *out)
{
    if (!n)
        return;
    ++*out;
    [[clang::musttail]] return walk(n - 1, out);
}
struct Pair { long a, b; };
Pair pairs(long n, long sum)
{
    if (!n)
        return {sum, n};
    [[clang::musttail]] return pairs(n - 1, sum + 2);
}
bool odd(long n);
bool even(long n)
{
    if (!n)
        return true;
    [[clang::musttail]] return odd(n - 1);
}
bool odd(long n)
{
    if (!n)
        return false;
    [[clang::musttail]] return even(n - 1);
}
struct V {
    virtual long step(long n) { if (!n) return 7; [[clang::musttail]] return this->step(n - 1); }
};

int main()
{
    long walked = 0;
    walk(10000000, &walked);
    V v;
    printf("%ld %ld %ld %d %ld\n", count(10000000, 0), walked,
           pairs(10000000, 0).a, even(10000001), v.step(10000000));
}
