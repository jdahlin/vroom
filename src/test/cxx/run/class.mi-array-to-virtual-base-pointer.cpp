/* [conv.array], [conv.ptr]/3: an array of a class with a virtual base, given
   where a pointer to that base is wanted: the first element's base, whose
   place a constant evaluation knows too */
struct V {
    int v = 3;
};
struct D : virtual V {
    int d = 4;
};
D a[3];
D b[2][2];
V *first()
{
    return a;
}
V *constant = a;
V &reference = *b[0];
int read(V *p)
{
    return p->v;
}
int main()
{
    D local[2];
    for (D &each : a)
        each.v = 7;
    b[0][0].v = 9;
    if (first() != &a[0] || first()->v != 7)
        return 1;
    if (constant != &a[0] || &reference != &b[0][0] || reference.v != 9)
        return 2;
    if (read(local) != 3 || read(a + 1) != 7)
        return 3;
    return 0;
}
