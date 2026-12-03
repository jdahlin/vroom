// [expr.new]/25-28: an array new-expression of a placement form whose initialization throws frees
// the storage with the matching placement deallocation function (operator delete[] with the same
// additional arguments), after destroying the elements already constructed ([except.ctor]/2), with
// and without an array cookie ([abi:array-cookies]).
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

static int live, freed, allocated;
static __SIZE_TYPE__ asked;
static void *storage;

struct Arena {
    int id;
};

void *operator new[](__SIZE_TYPE__ n, Arena a, int extra)
{
    allocated++;
    asked = n;
    storage = malloc(n + a.id);
    return storage;
}
void operator delete[](void *p, Arena a, int extra) noexcept
{
    if (a.id == 4 && extra == 9 && p == storage)
        freed++;
    free(p);
}

static int limit;

struct Plain {
    int v;
    Plain() : v(1)
    {
        if (live == limit)
            throw live;
        live++;
    }
};

struct Counted {
    int v;
    Counted() : v(2)
    {
        if (live == limit)
            throw 100 + live;
        live++;
    }
    ~Counted() { live--; }
};

template <class T> static int run(int count, int fail_at)
{
    live = freed = allocated = 0;
    limit = fail_at;
    try {
        T *p = new (Arena{4}, 9) T[count];
        int v = p[0].v;
        free(storage);
        return v;
    } catch (int e) {
        return e;
    }
}

static int run_dynamic(int count, int fail_at)
{
    live = freed = allocated = 0;
    limit = fail_at;
    try {
        Counted *p = new (Arena{4}, 9) Counted[count];
        int v = p[count - 1].v;
        free(storage);
        return v;
    } catch (int e) {
        return e;
    }
}

int main()
{
    if (run<Plain>(4, 99) != 1 || freed != 0 || allocated != 1)
        return 1;
    if (run<Plain>(4, 2) != 2 || freed != 1)
        return 2;
    if (run<Counted>(4, 99) != 2 || freed != 0)
        return 3;
    /* elements 0 and 1 built, destroyed, then the storage freed */
    if (run<Counted>(4, 2) != 102 || freed != 1 || live != 0)
        return 4;
    if (run_dynamic(5, 3) != 103 || freed != 1 || live != 0)
        return 5;
    if (run_dynamic(5, 99) != 2 || freed != 0 || live != 5)
        return 6;
    return 0;
}
