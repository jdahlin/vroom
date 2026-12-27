/* cxx-run-flags: -fexceptions */
// [expr.new]/13: an implementation may leave out the calls of a replaceable allocation function that a
// new-expression makes; not one that the program writes, or a class's own.
using size_t = decltype(sizeof 0);
namespace std
{
struct nothrow_t {
    explicit nothrow_t() = default;
};
extern const nothrow_t nothrow;
} // namespace std
void *operator new(size_t, const std::nothrow_t &) noexcept;
void *operator new[](size_t, const std::nothrow_t &) noexcept;
void *operator new(size_t, void *p) noexcept
{
    return p;
}
extern "C" int printf(const char *, ...);

static int made, freed, own, destroyed;

struct Shape {
    int sides;
    explicit Shape(int n) : sides(n)
    {
    }
    virtual ~Shape()
    {
        destroyed += sides;
    }
    virtual int area() const
    {
        return sides;
    }
};
struct Square : Shape {
    int *edge;
    explicit Square(int n) : Shape(4), edge(new int(n))
    {
    }
    ~Square() override
    {
        destroyed += *edge * 100;
        delete edge;
    }
    int area() const override
    {
        return *edge * *edge;
    }
};
struct Own {
    int x;
    static void *operator new(size_t n)
    {
        own++;
        return ::operator new(n);
    }
    static void operator delete(void *p)
    {
        own += 10;
        ::operator delete(p);
    }
};
struct Throws {
    int *p = new int(3);
    explicit Throws(int n)
    {
        if (n > 2) {
            delete p;
            throw n;
        }
    }
    ~Throws()
    {
        made += *p;
        delete p;
    }
};

static int shapes(int n)
{
    Shape *s = new Shape(n);
    int a = s->area();
    delete s;
    Shape *q = new Square(n);
    a += q->area();
    delete q;
    return a;
}
static int chosen(bool square, int n)
{
    Shape *s = nullptr;
    if (square)
        s = new Square(n);
    else
        s = new Shape(n);
    int a = s->area();
    delete s;
    return a;
}
static int throwing(int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        try {
            Throws *t = new Throws(i);
            r += *t->p;
            delete t;
        } catch (int k) {
            r += k * 1000;
        }
    }
    return r;
}
static int array(size_t n)
{
    int *p = new int[n];
    p[0] = 1;
    p[n - 1] += 2;
    int r = p[0];
    delete[] p;
    return r;
}
static bool none()
{
    char *p = new (std::nothrow) char[16];
    bool is_null = !p;
    delete[] p;
    return is_null;
}
static int placed(int n)
{
    alignas(Shape) unsigned char room[sizeof(Shape)];
    Shape *s = new (room) Shape(n);
    int a = s->area();
    s->~Shape();
    return a;
}

int main()
{
    volatile size_t one = 1;
    printf("%d %d\n", shapes(3), destroyed);
    printf("%d %d %d\n", chosen(true, 5), chosen(false, 6), destroyed);
    Own *o = new Own{7};
    int x = o->x;
    delete o;
    printf("%d %d\n", x, own);
    printf("%d %d\n", throwing(5), made);
    printf("%d %d\n", array(4), array(one));
    printf("%d %d %d\n", none(), placed(8), destroyed);
    void *p = ::operator new(8);
    freed = p != nullptr;
    ::operator delete(p);
    printf("%d\n", freed);
}
