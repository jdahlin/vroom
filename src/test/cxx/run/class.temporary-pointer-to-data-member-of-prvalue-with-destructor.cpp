// [expr.mptr.oper]/6, [class.temporary]/4: .* on a class prvalue with a
// destructor: the result is an xvalue of the temporary, which is destroyed
// at the end of the full-expression.
static int live;
static int destroyed;
struct Bits {
    int lo = 1;
    int hi = 2;
    Bits() { live++; }
    Bits(const Bits &o) : lo(o.lo), hi(o.hi) { live++; }
    ~Bits() { live--; destroyed++; }
};
static Bits make(int lo, int hi)
{
    Bits b;
    b.lo = lo;
    b.hi = hi;
    return b;
}
int main()
{
    int Bits::*mask = &Bits::hi;
    int r = make(3, 4).*mask;
    if (r != 4)
        return 1;
    if (live != 0)
        return 2;
    int before = destroyed;
    int q = (make(7, 8).*(&Bits::lo)) + 1;
    if (q != 8)
        return 3;
    if (destroyed != before + 1)
        return 4;
    return 0;
}
