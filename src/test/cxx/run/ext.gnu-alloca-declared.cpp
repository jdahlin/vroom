// [impl.clang] a declared alloca is __builtin_alloca, as <alloca.h> has it: the
// C library has no such function
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

extern "C" void *alloca(decltype(sizeof 0));

int sum(int n)
{
    auto *p = static_cast<int *>(alloca(n * sizeof(int)));
    for (int i = 0; i < n; i++)
        p[i] = i;
    int total = 0;
    for (int i = 0; i < n; i++)
        total += p[i];
    return total;
}

int main()
{
    check(sum(10) == 45 && sum(5000) == 12497500);
    return 0;
}
