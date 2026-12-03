// [except.ctor]/2-3, [class.dtor]/13, [expr.delete]/6-7: when one element's destructor throws, the
// elements whose destruction has not begun are still destroyed (last first): a local array, the elements
// of a delete[] and the object of a delete (whose storage is then freed: the deallocation function is still called), and a temporary
// array of a full-expression.
extern "C" void free(void *);

static int order[64], destroyed, throw_at = -1, freed;
struct E {
    int id;
    ~E() noexcept(false)
    {
        order[destroyed++] = id;
        if (id == throw_at)
            throw id;
    }
};
using A3 = E[3];
static void take(E (&&a)[3]) { (void)a; }
void operator delete(void *p) noexcept
{
    freed++;
    free(p);
}
void operator delete(void *p, __SIZE_TYPE__) noexcept
{
    freed++;
    free(p);
}
void operator delete[](void *p) noexcept
{
    freed++;
    free(p);
}
void operator delete[](void *p, __SIZE_TYPE__) noexcept
{
    freed++;
    free(p);
}

static bool same(const int *expected, int n)
{
    if (destroyed != n)
        return false;
    for (int i = 0; i < n; i++)
        if (order[i] != expected[i])
            return false;
    return true;
}

static int local(int at)
{
    destroyed = 0;
    throw_at = at;
    try {
        E before{1};
        E a[3] = {{10}, {11}, {12}};
        E grid[2][2] = {{{20}, {21}}, {{22}, {23}}};
        E after{2};
    } catch (int e) {
        return e;
    }
    return 0;
}

static int deleted(int at)
{
    destroyed = 0;
    throw_at = at;
    freed = 0;
    E *p = new E[3]{{10}, {11}, {12}};
    try {
        delete[] p;
    } catch (int e) {
        return e;
    }
    return 0;
}

static int deleted_one(int at)
{
    destroyed = 0;
    throw_at = at;
    freed = 0;
    E *p = new E{5};
    try {
        delete p;
    } catch (int e) {
        return e;
    }
    return 0;
}

static int temporary(int at)
{
    destroyed = 0;
    throw_at = at;
    try {
        E before{1};
        take(A3{{10}, {11}, {12}});
    } catch (int e) {
        return e;
    }
    return 0;
}

int main()
{
    static const int l[] = {2, 23, 22, 21, 20, 12, 11, 10, 1};
    if (local(-1) != 0 || !same(l, 9))
        return 1;
    for (int k = 0; k < 9; k++)
        if (local(l[k]) != l[k] || !same(l, 9))
            return 2 + k;
    static const int d[] = {12, 11, 10};
    if (deleted(-1) != 0 || !same(d, 3) || freed != 1)
        return 20;
    for (int k = 0; k < 3; k++)
        if (deleted(d[k]) != d[k] || !same(d, 3) || freed != 1)
            return 21 + k;
    static const int one[] = {5};
    if (deleted_one(-1) != 0 || !same(one, 1) || freed != 1)
        return 25;
    if (deleted_one(5) != 5 || !same(one, 1) || freed != 1)
        return 26;
    static const int t[] = {12, 11, 10, 1};
    if (temporary(-1) != 0 || !same(t, 4))
        return 30;
    for (int k = 0; k < 4; k++)
        if (temporary(t[k]) != t[k] || !same(t, 4))
            return 31 + k;
    return 0;
}
