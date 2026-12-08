/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:clang_vla] a cast to a variably modified type evaluates the bounds
   its type-id writes, as C's cast: a C-style cast, static_cast and
   reinterpret_cast */
char buffer[100];
int main()
{
    int n = 2;
    (void)(int (*)[++n])0;
    if (n != 3)
        return 1;
    (void)reinterpret_cast<char (*)[n++]>(buffer);
    if (n != 4)
        return 2;
    auto p = static_cast<char (*)[n++]>(nullptr);
    if (n != 5 || sizeof *p != 4)
        return 3;
    for (int i = 0; i < 3; i++)
        (void)(char (*)[n++])buffer;
    if (n != 8)
        return 4;
    return 0;
}
