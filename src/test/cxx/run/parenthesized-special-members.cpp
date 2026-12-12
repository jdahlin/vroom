// [dcl.meaning]/6, [class.ctor]/1: constructors, a destructor and member
// functions declared and defined with their declarator-ids in
// parentheses.
static int destroyed;
struct S {
    int v;
    (S)(int x);
    (~S)();
    S (twice)() const;
    int (get)() const;
};
(S::S)(int x) : v(x) {}
(S::~S)() { destroyed += v; }
S (S::twice)() const { return S(v * 2); }
int (S::get)() const { return v; }

int main()
{
    {
        S s(3);
        if (s.twice().get() != 6)
            return 1;
    }
    if (destroyed != 9)
        return 2;
    return 0;
}
