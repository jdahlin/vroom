/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 lowers no exceptions for it) */
// [expr.cond]/2: a throw-expression as the second or third operand: the
// result is the other one's, an lvalue of it here.
extern "C" int printf(const char *, ...);

int main()
{
    volatile bool truth = true;
    bool yes = truth, no = !yes;
    int one = 1;
    int thrown = 0;
    try {
        int &kept = yes ? one : throw 1;
        kept = 11;
        int other = no ? one : throw 2;
        thrown = other;
    } catch (int e) {
        thrown = e;
    }
    printf("%d %d\n", one, thrown);

}
