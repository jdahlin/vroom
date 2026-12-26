// [impl.clang] with Microsoft's extensions _alloca is __builtin_alloca,
// as <malloc.h> declares it, more than a page and in a template too
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

template <class T> int undeclared(T n)
{
    auto *p = static_cast<char *>(_alloca(n));
    for (T i = 0; i < n; i++)
        p[i] = 3;
    return p[0] + p[n - 1];
}

extern "C" void *__cdecl _alloca(decltype(sizeof 0));

int sum(int n)
{
    auto *p = static_cast<int *>(_alloca(n * sizeof(int)));
    check(!(reinterpret_cast<unsigned long long>(p) & 15));
    for (int i = 0; i < n; i++)
        p[i] = i;
    int total = 0;
    for (int i = 0; i < n; i++)
        total += p[i];
    return total;
}

int main()
{
    check(sum(10) == 45 && sum(50000) == 1249975000);
    check(undeclared(100000) == 6);
    return 0;
}
