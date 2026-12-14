// __builtin_object_size: an array row decays with its own bound, a base
// class is at its offset in the derived object, a reference member is sized
// by its referent, never by the object that holds the reference; n + p is
// p + n.
struct S { char a[4]; };
struct R { S &r; };
struct A { int a; };
struct B { int b; };
struct D : A, B { int c; };
struct Rows { char rows[2][8]; int end; };

__attribute__((noinline)) int row(Rows *p, char (*a)[4])
{
    if (__builtin_object_size(p->rows[0], 1) != 8)
        return 1;
    if (__builtin_object_size(p->rows[0] + 1, 1) != 7)
        return 2;
    if (__builtin_object_size(a[0], 1) != 4)
        return 3;
    return 0;
}

__attribute__((noinline)) int reference(R r)
{
    // the referent may be any storage: unknown
    if (__builtin_object_size(&r.r, 0) != (__SIZE_TYPE__)-1)
        return 4;
    if (__builtin_object_size(r.r.a, 0) != (__SIZE_TYPE__)-1)
        return 5;
    return 0;
}

int main()
{
    D d;
    if (__builtin_object_size(&static_cast<B *>(&d)->b, 0) != 8)
        return 10;
    char matrix[2][4];
    int ints[2][3];
    if (__builtin_object_size(matrix[0], 1) != 4)
        return 11;
    if (__builtin_object_size(ints[0], 1) != 12)
        return 12;
    char text[6];
    if (__builtin_object_size(2 + text, 0) != 4)
        return 13;
    Rows rows;
    S s;
    R r{s};
    char array[2][4];
    if (int bad = row(&rows, array))
        return 20 + bad;
    return reference(r);
}
