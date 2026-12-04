// [expr.new]/27-28: when the constructor of a placement new throws, the matching placement deallocation
// function is called with the same additional arguments as the allocation function, a placement
// argument that is a prvalue of class type included: the same object (no copy), destroyed once, at the
// end of the full-expression ([class.temporary]/4).
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

static int copies, destroyed, freed, live_tags;
static const void *seen_new, *seen_delete;

struct Tag {
    int id;
    const Tag *self;
    Tag(int i) : id(i), self(this) { live_tags++; }
    Tag(const Tag &o) : id(o.id), self(this)
    {
        copies++;
        live_tags++;
    }
    ~Tag()
    {
        destroyed++;
        live_tags--;
    }
};
struct Small {
    int a, b;
};

void *operator new(__SIZE_TYPE__ n, Tag t, int extra)
{
    seen_new = &t;
    if (t.self != &t || extra != 7)
        throw 99;
    return malloc(n + t.id);
}
void operator delete(void *p, Tag t, int extra) noexcept
{
    seen_delete = &t;
    if (t.self == &t && extra == 7 && t.id == 3)
        freed++;
    free(p);
}
void *operator new(__SIZE_TYPE__ n, Small s) { return malloc(n + s.a + s.b); }
void operator delete(void *p, Small s) noexcept
{
    if (s.a == 1 && s.b == 2)
        freed += 10;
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

static Tag make_tag() { return Tag(3); }

static int run(int x, bool from_call)
{
    copies = destroyed = freed = live_tags = 0;
    seen_new = seen_delete = nullptr;
    try {
        Thrower *p = nullptr;
        if (from_call)
            p = new (make_tag(), 7) Thrower(x);
        else
            p = new (Tag(3), 7) Thrower(x);
        int v = p->v;
        p->~Thrower();
        free(p);
        return v;
    } catch (int e) {
        return e;
    }
}

static int run_small(int x)
{
    freed = 0;
    try {
        Thrower *p = new (Small{1, 2}) Thrower(x);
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
        if (run(5, from_call) != 5 || freed != 0 || live_tags != 0 || destroyed != 1 + copies)
            return 1 + 10 * k;
        if (run(-1, from_call) != -1 || freed != 1 || live_tags != 0 || destroyed != 1 + copies)
            return 2 + 10 * k;
        /* the deallocation function sees the allocation function's object */
        if (seen_new != seen_delete)
            return 3 + 10 * k;
    }
    if (run_small(5) != 5 || freed != 0)
        return 30;
    if (run_small(-2) != -2 || freed != 10)
        return 31;
    return 0;
}
