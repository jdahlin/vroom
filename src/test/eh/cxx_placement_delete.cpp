// [expr.new]/27-28: when the initialization of a placement new-expression's object throws, the
// matching placement deallocation function frees the storage with the same additional arguments as
// the allocation function got, each argument evaluated once: a local's value, a call's result, a
// reference to a local, a default argument.
static int next_value, frees, freed_with, freed_default;
static char storage[64];
static int bumped() { return ++next_value; }

struct Arena {
    int id;
    int allocations;
};
struct Throws {
    int v;
    Throws(int x) : v(x)
    {
        if (x < 0)
            throw x;
    }
    /* a value */
    static void *operator new(unsigned long, int tag) { return storage + tag % 2; }
    static void operator delete(void *p, int tag)
    {
        if (p == storage + tag % 2)
            frees++;
        freed_with = tag;
    }
    /* a reference to an object of the caller's */
    static void *operator new(unsigned long, Arena &a)
    {
        a.allocations++;
        return storage + 8;
    }
    static void operator delete(void *p, Arena &a)
    {
        if (p == storage + 8)
            frees++;
        freed_with = a.id;
        a.allocations--;
    }
    /* a default argument */
    static void *operator new(unsigned long, char *where, long extra = bumped())
    {
        freed_default = static_cast<int>(extra);
        return where;
    }
    static void operator delete(void *p, char *where, long extra)
    {
        if (p == where)
            frees++;
        if (extra != freed_default)
            freed_default = -1;
    }
};

int main()
{
    int local = 5;
    try {
        new (local) Throws(-1);
    } catch (int) {
    }
    if (frees != 1 || freed_with != 5)
        return 1;
    /* a call's result: evaluated once, the same value freed */
    try {
        new (bumped()) Throws(-1);
    } catch (int) {
    }
    if (frees != 2 || freed_with != 1 || next_value != 1)
        return 2;
    Arena arena = {42, 0};
    try {
        new (arena) Throws(-1);
    } catch (int) {
    }
    if (frees != 3 || freed_with != 42 || arena.allocations != 0)
        return 3;
    try {
        new (storage + 16) Throws(-1);
    } catch (int) {
    }
    if (frees != 4 || freed_default != 2 || next_value != 2)
        return 4;
    /* no exception: nothing freed */
    Throws *t = new (local + 2) Throws(3);
    if (t->v != 3 || frees != 4)
        return 5;
    return 0;
}
