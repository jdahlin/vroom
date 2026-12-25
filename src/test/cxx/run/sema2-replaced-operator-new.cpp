//% flags -fsema2
/* [replacement.functions]/2: the program's own global operator new and
   operator delete take the place of the run time's, whose definitions are
   weak (src/test/rt/cxx-native.c) */
using Size = decltype(sizeof(0));
int made, gone;
void *operator new(Size n)
{
    made++;
    return __builtin_malloc(n);
}
void operator delete(void *p) noexcept
{
    gone++;
    __builtin_free(p);
}
void operator delete(void *p, Size) noexcept
{
    gone++;
    __builtin_free(p);
}

int main()
{
    int *p = new int(3);
    int value = *p;
    delete p;
    return value - 3 + (made - 1) + (gone - 1);
}
