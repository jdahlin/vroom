/* [expr.new]/25: "If any part of the object initialization described above terminates by throwing an
   exception, storage has been obtained for the object, and a suitable deallocation function can be found, the
   deallocation function is called to free the storage": the global operator delete, a class's own sized one,
   and no call when the allocation itself throws (libc++'s std::thread constructor, whose second allocation
   fails while the first object is made).  (Here, not in run/: it needs the host's unwinder.) */
extern "C" int printf(const char *, ...);
extern "C" void *malloc(unsigned long);
extern "C" void free(void *);

static int outstanding;
static int fail_at = -1;
static int allocations;

void *operator new(unsigned long n)
{
    if (allocations++ == fail_at)
        throw 1;
    outstanding++;
    return malloc(n);
}
void operator delete(void *p) noexcept
{
    if (p) {
        outstanding--;
        free(p);
    }
}

struct Throws {
    int x;
    Throws(bool b) : x(0)
    {
        if (b)
            throw 2;
    }
};

struct Own {
    int x;
    Own() : x(0) { throw 3; }
    static int freed;
    static void *operator new(unsigned long n) { return ::operator new(n); }
    static void operator delete(void *p, unsigned long n) noexcept
    {
        if (n == sizeof(Own))
            freed++;
        ::operator delete(p);
    }
};
int Own::freed;

/* a constructor that allocates: the failure of that allocation, when the object itself has been allocated */
struct Inner {
    int *p;
    Inner() : p(new int(4)) {}
};

static int global_delete()
{
    try {
        Throws *t = new Throws(true);
        return t->x + 100;
    } catch (int) {
        return outstanding;
    }
}

static int class_delete()
{
    try {
        new Own;
    } catch (int) {
        return Own::freed == 1 ? outstanding : -1;
    }
    return -2;
}

static int nested_allocation()
{
    int bad = 0;
    for (int at = 0; at < 3; at++) {
        allocations = 0;
        fail_at = at;
        try {
            Inner *i = new Inner;
            delete i->p;
            delete i;
            bad += at != 2;
        } catch (int) {
            bad += outstanding;
        }
    }
    fail_at = -1;
    return bad;
}

int main()
{
    int bad = 0;
    bad += global_delete() != 0;
    bad += class_delete() != 0;
    bad += nested_allocation() != 0;
    bad += outstanding != 0;
    printf("%d\n", bad);
    return bad;
}
