// Loops over arrays of records inside an object, counted by 64-bit numbers that only the test
// reads beside the element's address (vir/pass/induction-offsets.cpp), with the array's place in
// the displacement (row-offsets.cpp) and first tests known when compiled (rotate-loops.cpp).
struct Record {
    int a, b, c;
};
struct Object {
    long long header[3];
    Record records[40];
    int behind;
};

__attribute__((noinline)) int fields(const Object *o)
{
    int s = 0;
    for (unsigned long long i = 0; i < 40; i++)
        s = s * 3 + o->records[i].b - o->records[i].c;
    return s;
}
__attribute__((noinline)) int by_three(const Object *o)
{
    int s = 0;
    for (long long i = 2; i <= 38; i += 3)
        s = s * 5 + o->records[i].a;
    return s;
}
__attribute__((noinline)) void store(Object *o, int x)
{
    for (unsigned long long i = 0; i < 40; i++) {
        o->records[i].c = x;
        o->records[i].a += o->records[i].b;
    }
}
__attribute__((noinline)) int never(const Object *o)
{
    int s = 11;
    for (unsigned long long i = 40; i < 40; i++)
        s += o->records[i].a;
    return s;
}
__attribute__((noinline)) int from(const Object *o, unsigned long long first, unsigned long long end)
{
    int s = 0;
    for (unsigned long long i = first; i < end; i++)
        s = s * 3 + o->records[i].a;
    return s;
}
/* (a start past the end: scaled numbers would wrap) */
__attribute__((noinline)) int far(const Object *o)
{
    return from(o, 1ull << 62, 4) + from(o, 5, 4);
}
__attribute__((noinline)) unsigned long long index_of(const Object *o, int a)
{
    unsigned long long i = 0;
    for (; i < 40; i++)
        if (o->records[i].a == a)
            break;
    return i;
}

int main()
{
    static Object o;
    for (int i = 0; i < 40; i++)
        o.records[i] = {i * 7, i * i, 40 - i};
    o.behind = 99;
    unsigned s = 0, t = 0, u = 0;
    for (int i = 0; i < 40; i++)
        s = s * 3 + static_cast<unsigned>(i * i - (40 - i));
    for (int i = 2; i <= 38; i += 3)
        t = t * 5 + static_cast<unsigned>(i * 7);
    for (int i = 3; i < 9; i++)
        u = u * 3 + static_cast<unsigned>(i * 7);
    if (static_cast<unsigned>(fields(&o)) != s)
        return 1;
    if (static_cast<unsigned>(by_three(&o)) != t)
        return 2;
    if (never(&o) != 11 || far(&o) != 0)
        return 3;
    if (static_cast<unsigned>(from(&o, 3, 9)) != u)
        return 4;
    if (index_of(&o, 21) != 3 || index_of(&o, 5) != 40)
        return 5;
    store(&o, -4);
    for (int i = 0; i < 40; i++)
        if (o.records[i].c != -4 || o.records[i].a != i * 7 + i * i)
            return 6;
    if (o.behind != 99 || o.header[2])
        return 7;
    return 0;
}
