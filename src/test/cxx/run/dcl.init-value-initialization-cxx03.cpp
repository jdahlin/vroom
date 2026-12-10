// C++03: S() of a class with a const member is zero-initialized (and has a
// member to read); an unused friend's ill-formed body is no use of the
// class's implicit constructor; an unnamed bit-field leaves a class POD;
// a long chain of derivations is judged once per class.
/* cxx-run-flags: -std=c++98 */
struct S {
    const int n;
};

struct C {
    int &r;
};
template <class T>
struct X {
    friend void unused(X) { T c; }
};
X<C> x;

class P {
    int : 4;
};

struct C0 {
    const int n;
};
#define NEXT(a, b) \
    struct C##b : C##a { \
    };
NEXT(0, 1) NEXT(1, 2) NEXT(2, 3) NEXT(3, 4) NEXT(4, 5) NEXT(5, 6)
NEXT(6, 7) NEXT(7, 8) NEXT(8, 9) NEXT(9, 10) NEXT(10, 11) NEXT(11, 12)
NEXT(12, 13) NEXT(13, 14) NEXT(14, 15) NEXT(15, 16) NEXT(16, 17)
NEXT(17, 18) NEXT(18, 19) NEXT(19, 20) NEXT(20, 21) NEXT(21, 22)
NEXT(22, 23) NEXT(23, 24) NEXT(24, 25) NEXT(25, 26) NEXT(26, 27)
NEXT(27, 28) NEXT(28, 29) NEXT(29, 30) NEXT(30, 31) NEXT(31, 32)

int jumps()
{
    goto done;
    P p;
done:
    return __is_pod(P) ? 0 : 1;
}

int main()
{
    if (S().n != 0 || C32().n != 0 || jumps())
        return 1;
    return 0;
}
