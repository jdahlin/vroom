// [expr.type]/3.6, [conv.qual]/3: the composite pointer type of pointers to
// pointers that are similar types is their cv-combined type, so `I == B`
// compares "pointer to const pointer to const P" with "pointer to pointer to
// const P" (llvm's `const Elf_Phdr *const *I == LoadSegments.begin()`).
struct P {
    int v;
};

template <class T> struct Box {
    T v;
};

static int compare(const P *const *i, const P **b, const P *const *cb)
{
    int r = 0;
    if (i == b)
        r |= 1;
    if (b == i)
        r |= 2;
    if (cb == b)
        r |= 4;
    if (i <= b)
        r |= 8;
    if (b >= cb)
        r |= 16;
    return r;
}

template <class T> static int compare_template(const Box<T> *const *i, Box<T> **b)
{
    if (i == b)
        return 1;
    return 0;
}

static int three_levels(int ***a, const int *const *const *b)
{
    if (a == b)
        return 1;
    return 0;
}

int main()
{
    P p{1};
    const P *q = &p;
    const P **b = &q;
    if (compare(b, b, b) != 31)
        return 1;
    Box<int> box{2};
    Box<int> *bp = &box;
    if (compare_template<int>(&bp, &bp) != 1)
        return 2;
    int n = 5;
    int *np = &n;
    int **npp = &np;
    int ***nppp = &npp;
    if (three_levels(nppp, nppp) != 1)
        return 3;
    return 0;
}
