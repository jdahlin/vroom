// [dcl.init.aggr]/5.1: default member initializer referencing `this` in
// aggregate initialization (both named variable and prvalue temporary).

struct Pair {
    int a;
    int b = a * 2 + 1;
    int sum() const { return a + b; }
};

int main()
{
    Pair p{10};
    if (p.b != 21)
        return 1;
    if (Pair{5}.sum() != 16)
        return 2;
    return 0;
}
