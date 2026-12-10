/* cxx-run-flags: -std=c++98 */
// [class.copy.assign]/12 before C++11: the implicit copy assignment
// operator calls each subobject's assignment operator, a base's and a
// member's user-declared one included, in declaration order.
static int calls = 0;
static int order[4];

struct Counted {
    int v;
    Counted() : v(0) {}
    Counted &operator=(const Counted &o)
    {
        v = o.v + 100;
        order[calls++] = v;
        return *this;
    }
};

struct Base {
    int b;
    Base &operator=(const Base &o)
    {
        b = o.b * 2;
        order[calls++] = -1;
        return *this;
    }
};

struct Holder : Base {
    Counted c;
    int plain;
    Counted array[2];
};

int main()
{
    Holder x, y;
    y.b = 3;
    y.c.v = 4;
    y.plain = 5;
    y.array[0].v = 6;
    y.array[1].v = 7;
    x = y;
    if (x.b != 6 || x.c.v != 104 || x.plain != 5)
        return 1;
    if (x.array[0].v != 106 || x.array[1].v != 107)
        return 2;
    if (calls != 4 || order[0] != -1 || order[1] != 104 || order[3] != 107)
        return 3;
    return 0;
}
