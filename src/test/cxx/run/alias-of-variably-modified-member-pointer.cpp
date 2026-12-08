/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:clang_vla] a block-scope alias of a variably modified type
   evaluates its bounds where it is declared, also those of a pointer to
   member's array (which C's offset keeps no type for) */
struct C {
};
int main()
{
    int n = 2;
    using M = int(C::*)[n++];
    if (n != 3)
        return 1;
    typedef char(C::*N)[n++];
    if (n != 4)
        return 2;
    typedef int T[n++];
    using U = char (*)[n++];
    if (n != 6 || sizeof(T) != 16)
        return 3;
    return 0;
}
