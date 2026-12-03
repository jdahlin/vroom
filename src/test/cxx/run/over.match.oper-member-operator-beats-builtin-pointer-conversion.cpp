// [over.match.oper]/3.3, [over.ics.rank]/3.3: a member operator taking a
// pointer to the base binds the class operand better than the built-in
// candidate, which converts it through a conversion function; the derived
// pointer operand needs a pointer conversion for the member, which does not
// make the built-in better (LLVM's SCEVUse != const SCEVAddRecExpr *).
struct Base {
    int v;
};
struct Derived : Base {};

struct Use {
    const Base *p;
    Use(const Base *q) : p(q) {}
    operator const Base *() const { return p; }
    bool operator==(const Base *r) const { return p == r; }
    bool operator!=(const Base *r) const { return p != r; }
};

int main()
{
    Derived d;
    Derived other;
    const Derived *pd = &d;
    const Derived *po = &other;
    Use u(pd);
    if (!(u == pd))
        return 1;
    if (u != pd)
        return 2;
    if (!(u != po))
        return 3;
    return 0;
}
