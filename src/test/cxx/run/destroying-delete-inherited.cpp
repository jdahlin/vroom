/* cxx-run-flags: -std=c++20 -fno-sema2 */
/* [expr.delete]/6, /10, /11: a destroying operator delete inherited from a
   base class gets the pointer converted to that base, and the deleted
   object's size (WebKit's Callee : NativeCallee) */
namespace std {
struct destroying_delete_t {
    explicit destroying_delete_t() = default;
};
} // namespace std

static void *freed;
static unsigned long freed_size;
static int destroyed;

struct First {
    long first = 1;
};

struct Base {
    int kind = 2;
    void operator delete(Base *b, std::destroying_delete_t)
    {
        freed = b;
        destroyed += b->kind;
    }
};

struct Derived : First, Base {
    long more = 3;
    ~Derived() { destroyed += 100; }
};

struct SizedBase {
    int kind = 4;
    void operator delete(SizedBase *b, std::destroying_delete_t,
                         decltype(sizeof 0) size)
    {
        freed = b;
        freed_size = size;
    }
};

struct SizedDerived : First, SizedBase {
    long more[5];
};

template <class T> void release(T *p)
{
    delete p;
}

int main()
{
    static Derived d;
    release(&d);
    if (freed != static_cast<Base *>(&d) || destroyed != 2)
        return 1;
    static SizedDerived s;
    release(&s);
    if (freed != static_cast<SizedBase *>(&s) || freed_size != sizeof s)
        return 2;
    freed = &d;
    release(static_cast<Derived *>(nullptr));
    return freed != &d;
}
