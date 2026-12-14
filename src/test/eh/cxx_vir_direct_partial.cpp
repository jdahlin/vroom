// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _Z5arrayi
// eh-prebuilt: _Z6listedv
// eh-prebuilt: _Z6placedPv
// eh-prebuilt: _Z4dropP5Throw
// eh-prebuilt: _Z4rootP4Base
// eh-prebuilt: _Z7cleanupi
// eh-prebuilt: _Z5scopev
// eh-prebuilt: _Z8assignedR3BoxRKS_
// what is destroyed and freed when a construction, a destructor or a cleanup
// function throws ([except.ctor]/3, [expr.new]/25, [expr.delete]/7)
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);

static unsigned long long trace;
static void note(int n)
{
    trace = trace * 37 + n;
}
void *operator new(__SIZE_TYPE__ n)
{
    return malloc(n);
}
void *operator new[](__SIZE_TYPE__ n)
{
    return malloc(n);
}
void *operator new[](__SIZE_TYPE__, void *p) noexcept
{
    return p;
}
void operator delete(void *p) noexcept
{
    note(1);
    free(p);
}
void operator delete(void *p, __SIZE_TYPE__) noexcept
{
    note(1);
    free(p);
}
void operator delete[](void *p) noexcept
{
    note(2);
    free(p);
}
void operator delete[](void *p, __SIZE_TYPE__) noexcept
{
    note(2);
    free(p);
}

static int made, limit;
struct Item {
    int id;
    Item() : id(++made)
    {
        if (id == limit)
            throw id;
        note(3 + id);
    }
    Item(int) : Item()
    {
    }
    ~Item()
    {
        note(20 + id);
    }
};
[[gnu::noinline]] void array(int n)
{
    delete[] new Item[n];
}
[[gnu::noinline]] void listed()
{
    delete[] new Item[3]{1, 2, 3};
}
[[gnu::noinline]] void placed(void *room)
{
    Item *p = new (room) Item[4];
    for (int i = 0; i < 4; i++)
        p[i].~Item();
}

struct Throw {
    ~Throw() noexcept(false)
    {
        note(30);
        throw 30;
    }
};
[[gnu::noinline]] void drop(Throw *p)
{
    delete p;
}
struct Base {
    virtual ~Base() noexcept(false)
    {
        note(31);
        throw 31;
    }
};
[[gnu::noinline]] void root(Base *p)
{
    ::delete p;
}

static void bad(int *p)
{
    note(32);
    if (*p)
        throw 32;
}
struct Local {
    int v;
    ~Local()
    {
        note(v);
    }
};
[[gnu::noinline]] void cleanup(int n)
{
    Local a{33};
    int x __attribute__((cleanup(bad))) = n;
    Local b{34};
}
[[gnu::noinline]] void scope()
{
    Local a{35};
    Throw t;
    Local b{36};
}

struct Element {
    int v = 0;
    Element &operator=(const Element &o)
    {
        if (o.v)
            throw o.v;
        return *this;
    }
};
struct Box {
    Element e[2];
};
[[gnu::noinline]] void assigned(Box &a, const Box &b)
{
    a = b;
}

struct V {
    int v = 1;
    virtual ~V()
    {
        note(10);
    }
};
struct Delegates : virtual V {
    Delegates()
    {
        note(11);
    }
    Delegates(int n) : Delegates()
    {
        throw n;
    }
    ~Delegates() override
    {
        note(12);
    }
};
struct Derived : Delegates {
    Derived() : Delegates(13)
    {
    }
};

template <class F> static void run(F f, int at)
{
    made = 0;
    limit = at;
    try {
        f();
        note(14);
    } catch (int v) {
        note(v);
    }
}

int main()
{
    alignas(Item) static unsigned char room[4 * sizeof(Item)];
    static Box a, b;
    b.e[1].v = 15;
    run([] { array(4); }, 3);
    run([] { listed(); }, 3);
    run([] { placed(room); }, 3);
    run([] { drop(new Throw); }, 0);
    run([] { root(new Base); }, 0);
    run([] { cleanup(1); }, 0);
    run([] { cleanup(0); }, 0);
    run([] { scope(); }, 0);
    run([] { assigned(a, b); }, 0);
    run([] { Delegates d(16); }, 0);
    run([] { Derived d; }, 0);
    // (clang's value)
    return trace != 4185375794593951738ULL;
}
