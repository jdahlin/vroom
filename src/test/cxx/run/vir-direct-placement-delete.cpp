/* [expr.new]/25, /28: an exception from the initialization of a placement
   new-expression's object frees it by the placement deallocation function,
   passed the same arguments, each evaluated once */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols */
extern "C" int printf(const char *, ...);

/* (the run time's functions: the direct builder has no throw yet) */
extern "C" void *__cxa_allocate_exception(unsigned long) noexcept;
extern "C" void __cxa_throw(void *, void *, void (*)(void *));
extern "C" char _ZTIi[];

static void raise()
{
    __cxa_throw(__cxa_allocate_exception(sizeof(int)), _ZTIi, nullptr);
}

static char room[64];
static int evaluated;

struct Arena {
    int id;
};

static Arena one = {1};

static int next()
{
    return ++evaluated;
}

struct Node {
    int v;
    Node(int x) : v(x)
    {
        if (x)
            raise();
    }
    void *operator new(unsigned long, Arena &, int tag, long other = 9)
    {
        printf("new %d %ld\n", tag, other);
        return room;
    }
    void operator delete(void *p, Arena &a, int tag, long other)
    {
        printf("delete %d %d %d %ld\n", p == room, a.id, tag, other);
    }
};

int main()
{
    for (int i = 0; i < 3; i++) {
        try {
            Node *n = new (one, next()) Node(i);
            printf("made %d\n", n->v);
        } catch (...) {
            printf("caught %d\n", i);
        }
    }
    printf("evaluated %d\n", evaluated);
    return 0;
}
