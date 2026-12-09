// a conditional of two pointers to member functions
/* cxx-run-vflags: -fvir-cxx=only */
struct S {
    int one() { return 1; }
    int two() { return 2; }
};
typedef int (S::*Fn)();
__attribute__((noinline)) int pick(S &s, int c)
{
    Fn f = c ? &S::one : &S::two;
    return (s.*f)();
}
int main()
{
    S s;
    return pick(s, 1) != 1 || pick(s, 0) != 2;
}
