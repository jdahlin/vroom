/* [expr.delete]/9: ::delete of a class with a virtual destructor calls the
   global deallocation function, on the most derived object, not the
   class's */
extern "C" int printf(const char *, ...);
extern "C" void *malloc(unsigned long);
extern "C" void free(void *);

static char *base;
static int destroyed, own, global;

void *operator new(unsigned long n) { return malloc(n); }
void operator delete(void *p) noexcept
{
    global++;
    printf("global %d\n", static_cast<int>(static_cast<char *>(p) - base));
    free(p);
}
void operator delete(void *p, unsigned long n) noexcept
{
    global++;
    printf("global %d %lu\n", static_cast<int>(static_cast<char *>(p) - base),
           n);
    free(p);
}

struct A {
    long a = 1;
    virtual ~A() { destroyed += 1; }
    static void operator delete(void *p)
    {
        own++;
        free(p);
    }
};
struct B {
    long b = 2;
    virtual ~B() = default;
};
struct C : A, B {
    long c = 3;
    ~C() override { destroyed += 10; }
};

template <class T> T *keep(C *p)
{
    base = reinterpret_cast<char *>(p);
    return p;
}

int main()
{
    ::delete keep<A>(new C);
    ::delete keep<B>(new C);
    A *null = nullptr;
    ::delete null;
    printf("%d %d %d\n", destroyed, own, global);
    delete keep<A>(new C);
    printf("%d %d %d\n", destroyed, own, global);
    return 0;
}
