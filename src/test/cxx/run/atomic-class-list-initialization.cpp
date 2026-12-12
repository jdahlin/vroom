/* [ext:clang_atomic] an _Atomic of class type initialized from a braced
   list of one expression of that class holds that value. */
/* cxx-run-flags: -std=c++11 -Wno-c11-extensions */
struct X {
    int n, m;
};
_Atomic(X) global = {X{3, 4}};
_Atomic(X) direct{X{5, 6}};
int main()
{
    X a = __c11_atomic_load(&global, __ATOMIC_SEQ_CST);
    X b = __c11_atomic_load(&direct, __ATOMIC_SEQ_CST);
    if (a.n != 3 || a.m != 4)
        return 1;
    if (b.n != 5 || b.m != 6)
        return 2;
    return 0;
}
