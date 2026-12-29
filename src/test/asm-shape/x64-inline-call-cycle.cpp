/* Two functions that call each other are copied into a caller once, as one that calls itself is: the
 * call back to the first stays a call.
 *
 * Why: the destructor of LLVM's APFloat ends a DoubleAPFloat, whose destructor ends an array of
 * APFloat.  The copies went on until the caller was full, and APFloat.o had 7.6 times the code
 * clang gives it; `ends_two` had 9 KiB.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: ends_two: call
 * NO-TEXT: ends_two: (?:.*\n){150}
 */
struct Number;
struct Pair {
    Number *parts;
    inline ~Pair();
};
struct Number {
    union {
        const void *kind;
        Pair pair;
    };
    Number(int);
    ~Number()
    {
        if (kind)
            pair.~Pair();
    }
};
Pair::~Pair()
{
    if (parts)
        delete[] parts;
}
void use(Number &);
extern "C" void ends_two()
{
    Number a(1), b(2);
    use(a);
    use(b);
}
