// [dcl.meaning.general]/6: a parenthesized declarator-id on a member function
// preserves its cv-qualifier-seq (e.g. `int (min)() const`).

struct Bounds {
    int lo;
    int hi;
    int(min)() const { return lo; }
    int(max)() const { return hi; }
};

int main()
{
    const Bounds b{3, 9};
    if ((b.min)() != 3)
        return 1;
    if ((b.max)() != 9)
        return 2;
    return 0;
}
