// [replacement.functions]/2: a program's own operator new and operator delete take the place of the
// library's, in the library's calls too.  `delete p` calls the sized form, which is libstdc++'s and
// calls operator delete(void *) by its PLT; new[] and delete[] reach the single forms the same way.
// vlink left the program's definitions out of .dynsym, so libstdc++ called its own.
extern "C" void *malloc(unsigned long);
extern "C" void free(void *);
extern "C" int printf(const char *, ...);

static int made, gone;
/* volatile: a new-expression and its delete may be left out together */
static int *volatile one, *volatile several;
void *operator new(unsigned long n)
{
    made++;
    return malloc(n);
}
void operator delete(void *p) noexcept
{
    gone++;
    free(p);
}

int main()
{
    one = new int(3);
    if (made != 1 || *one != 3)
        return 1;
    delete one;
    if (gone != 1)
        return 2;
    several = new int[4];
    if (made != 2)
        return 3;
    delete[] several;
    if (gone != 2)
        return 4;
    printf("made %d, gone %d\n", made, gone);
    return 0;
}
