/* [abi:class-types], [conv.ptr]/3: a virtual base of a variable, whose cast the
   analysis folds, is where the complete object has it; through a pointer,
   where its table says */
struct B { int b = 1; };
struct L : virtual B { int l = 2; };
struct R : virtual B { int r = 3; };
struct D : L, R { int d = 4; };
static long distance(const void *a, const void *b)
{
    return static_cast<const char *>(a) - static_cast<const char *>(b);
}
int main()
{
    D x;
    x.b = 7;
    L *l = &x;
    B &bound = x;
    B *cast = (B *)&x;
    if (bound.b != 7 || cast->b != 7 || ((B &)x).b != 7)
        return 1;
    if (static_cast<B *>(l)->b != 7 || static_cast<B *>(&x) != cast)
        return 2;
    if (distance((B *)&x, &x) != distance(cast, &x) || !distance(cast, &x))
        return 3;
    return 0;
}
