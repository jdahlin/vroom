// [expr.new]/27-28 with a placement argument of a [[clang::trivial_abi]] class: passed in registers
// though its copy and destruction are not trivial.  As clang: the argument is built once, both the
// allocation and the placement deallocation function get its bits, and each, as the callee, destroys
// its parameter (the caller destroys nothing, the copy constructor never runs).
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

static int built, copies, destroyed, freed, sum;

struct [[clang::trivial_abi]] Handle {
    int id;
    Handle(int i) : id(i) { built++; }
    Handle(const Handle &o) : id(o.id + 100) { copies++; }
    ~Handle()
    {
        destroyed++;
        sum += id;
    }
};

void *operator new(__SIZE_TYPE__ n, Handle h, int extra)
{
    if (extra != 7)
        throw 99;
    return malloc(n + h.id);
}
void operator delete(void *p, Handle h, int extra) noexcept
{
    if (h.id == 3 && extra == 7)
        freed++;
    free(p);
}

struct Thrower {
    int v;
    Thrower(int x) : v(x)
    {
        if (x < 0)
            throw x;
    }
};

static Handle make(int i) { return Handle(i); }

static int run(int x, bool from_call)
{
    built = copies = destroyed = freed = sum = 0;
    try {
        Thrower *p = nullptr;
        if (from_call)
            p = new (make(3), 7) Thrower(x);
        else
            p = new (Handle(3), 7) Thrower(x);
        int v = p->v;
        p->~Thrower();
        free(p);
        return v;
    } catch (int e) {
        return e;
    }
}

int main()
{
    for (int k = 0; k < 2; k++) {
        bool from_call = k != 0;
        if (run(5, from_call) != 5 || freed != 0 || built != 1 || copies != 0 || destroyed != 1 ||
            sum != 3)
            return 1 + 10 * k;
        /* destroyed by operator new and again by operator delete, each its own parameter */
        if (run(-1, from_call) != -1 || freed != 1 || built != 1 || copies != 0 ||
            destroyed != 2 || sum != 6)
            return 2 + 10 * k;
    }
    return 0;
}
