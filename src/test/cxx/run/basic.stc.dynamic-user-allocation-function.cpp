// [basic.stc.dynamic]/2, [new.delete.single]: the implicit declarations of
// the global allocation functions and a program's own: a user declaration
// before the first new-expression is the same function the implicit one
// would be, and a replacement defined after the use still takes the calls.
typedef __SIZE_TYPE__ size_t;
void *operator new(size_t n) noexcept(false);
void operator delete(void *p) noexcept;

static char arena[256];
static size_t used;
static int allocations;
static int releases;

struct Early {
    int v;
};

int use_early()
{
    Early *e = new Early{5};
    int v = e->v;
    delete e;
    return v;
}

void *operator new(size_t n) noexcept(false)
{
    allocations++;
    void *p = arena + used;
    used += (n + 15) & ~static_cast<size_t>(15);
    return p;
}

void operator delete(void *) noexcept
{
    releases++;
}

int main()
{
    if (use_early() != 5)
        return 1;
    int *p = new int(7);
    int v = *p;
    delete p;
    if (v != 7 || allocations != 2 || releases != 2)
        return 2;
    return 0;
}
