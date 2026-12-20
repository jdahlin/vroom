/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mfct]: member functions sema2 analyses: declared, defined in the
   class, a body analysed once the class is complete */
struct S {
    int f();
    int g()
    {
        return 1;
    }
    void h()
    {
    }
    S self();
    int x;
};
template <class T> struct A {
    int f()
    {
        return 2;
    }
};
int main()
{
    return 0;
}
