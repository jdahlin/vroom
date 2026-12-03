// [except.ctor]/3: when a destructor throws, the subobjects whose destruction has not begun are still
// destroyed, the elements of a member array included: one element's destructor throwing destroys the
// elements before it, then the members declared before the array ([class.dtor]/13: last first).
static int order[32], destroyed, throw_at = -1;
struct E {
    int id;
    ~E() noexcept(false)
    {
        order[destroyed++] = id;
        if (id == throw_at)
            throw id;
    }
};
struct Holder {
    E before;
    E elements[4];
    E grid[2][2];
    E after;
    Holder()
        : before{1}, elements{{10}, {11}, {12}, {13}}, grid{{{20}, {21}}, {{22}, {23}}},
          after{2}
    {
    }
    ~Holder() noexcept(false) {}
};

static bool same(const int *expected, int n)
{
    if (destroyed != n)
        return false;
    for (int i = 0; i < n; i++)
        if (order[i] != expected[i])
            return false;
    return true;
}

static int run(int at)
{
    destroyed = 0;
    throw_at = at;
    try {
        Holder h;
    } catch (int e) {
        return e;
    }
    return 0;
}

int main()
{
    static const int all[] = {2, 23, 22, 21, 20, 13, 12, 11, 10, 1};
    if (run(-1) != 0 || !same(all, 10))
        return 1;
    /* each element in turn throws: the rest are destroyed all the same */
    for (int k = 0; k < 10; k++) {
        if (run(all[k]) != all[k] || !same(all, 10))
            return 2 + k;
    }
    return 0;
}
