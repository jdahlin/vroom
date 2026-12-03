/* [except.ctor]/3: a constructor or destructor that exits by an exception destroys the fully
   constructed subobjects, last first; [expr.new]/25: a new-expression whose initialization throws
   frees the storage with the matching deallocation function (sized, placement), and an array's
   elements built so far are destroyed */
static int log_[64], n;
static int live;
struct M {
    int id;
    M(int i) : id(i)
    {
        if (i < 0)
            throw i;
        live++;
        log_[n++] = i;
    }
    ~M()
    {
        live--;
        log_[n++] = -id;
    }
};
struct Base {
    M m;
    Base() : m(1) {}
    ~Base() {}
};
/* the body throws: members, then the base */
struct Body : Base {
    M a, b;
    Body(int k) : a(2), b(3)
    {
        if (k)
            throw 10;
    }
};
/* a member array whose third element throws */
struct Array {
    M first;
    M elements[3];
    Array() : first(4), elements{5, 6, -7} {}
};
/* a destructor that throws destroys its members ([except.ctor]/3, [class.dtor]/13) */
struct Throwing {
    M a, b;
    Throwing() : a(8), b(9) {}
    ~Throwing() noexcept(false) { throw 11; }
};
/* a delegating constructor: once the target constructor finished, the destructor runs
   ([except.ctor]/4) */
static int delegated_destroyed;
struct Delegating {
    M a;
    Delegating(int) : a(12) {}
    Delegating() : Delegating(0) { throw 13; }
    ~Delegating() { delegated_destroyed++; }
};
static int class_frees, placement_frees;
static char storage[256];
struct Counted {
    M m;
    Counted(int k) : m(k) {}
    static void *operator new(unsigned long) { return storage; }
    static void operator delete(void *p, unsigned long)
    {
        if (p == storage)
            class_frees++;
    }
    static void *operator new(unsigned long, int) { return storage; }
    static void operator delete(void *p, int)
    {
        if (p == storage)
            placement_frees++;
    }
};
struct Element {
    M m;
    Element() : m(live == 2 ? -20 : 20) {}
};
static bool same(const int *want, int count)
{
    if (n != count)
        return false;
    for (int i = 0; i < count; i++)
        if (log_[i] != want[i])
            return false;
    return true;
}
int main()
{
    try {
        Body b(1);
        return 1;
    } catch (int e) {
        if (e != 10)
            return 2;
    }
    int want[] = {1, 2, 3, -3, -2, -1};
    if (!same(want, 6) || live)
        return 3;
    n = 0;
    try {
        Array a;
        return 4;
    } catch (int e) {
        if (e != -7)
            return 5;
    }
    int want2[] = {4, 5, 6, -6, -5, -4};
    if (!same(want2, 6) || live)
        return 6;
    n = 0;
    try {
        Throwing t;
    } catch (int e) {
        if (e != 11)
            return 7;
    }
    int want3[] = {8, 9, -9, -8};
    if (!same(want3, 4) || live)
        return 8;
    try {
        Delegating d;
        return 9;
    } catch (int e) {
        if (e != 13 || delegated_destroyed != 1 || live)
            return 10;
    }
    try {
        new Counted(-1);
        return 11;
    } catch (int) {
    }
    if (class_frees != 1)
        return 12;
    try {
        new (5) Counted(-2);
        return 13;
    } catch (int) {
    }
    if (placement_frees != 1 || class_frees != 1)
        return 14;
    try {
        new Element[4];
        return 15;
    } catch (int e) {
        if (e != -20 || live)
            return 16;
    }
    try {
        Element *e = new Element[1];
        delete[] e;
    } catch (int) {
        return 17;
    }
    if (live)
        return 18;
    return 0;
}
