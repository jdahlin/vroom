/* cxx-run-requires: os!=windows */
/* (Microsoft's names have no condition: overloads that differ in one alone are refused) */
// [class.mem], clang's enable_if: a constructor with a condition on its
// parameter overloads one of the same type without it (abseil's SpinLock)
extern "C" int printf(const char *, ...);
struct lock {
    int how;
    explicit lock(int m) : how(m + 10) {}
    explicit lock(int m) __attribute__((enable_if(m == 1, "default"))) : how(1)
    {
    }
};
int main(int argc, char **)
{
    lock a(1), b(2), c(argc);
    printf("%d %d %d\n", a.how, b.how, c.how);
    return a.how != 1 || b.how != 12 || c.how != 11;
}
