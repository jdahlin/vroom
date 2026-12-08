/* cxx-run-flags: -fwrapv */
/* cxx-run-vflags: -fvir-cxx=only */
// -fwrapv: the comparison of a sum that overflows is not folded
extern "C" int printf(const char *, ...);

__attribute__((noinline)) int greater_after_one(int x)
{
    int next = x + 1;
    next -= 0;
    return x + 1 > x || next > x;
}

int main()
{
    volatile int largest = 0x7fffffff;
    printf("%d\n", greater_after_one(largest));
    return greater_after_one(largest);
}
