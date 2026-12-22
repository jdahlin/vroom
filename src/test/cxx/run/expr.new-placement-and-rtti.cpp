/* cxx-run-requires: os!=windows */
/* (sema2 refuses a try-block for the Microsoft ABI; __dynamic_cast is the Itanium run time's) */
//% flags -fexceptions
/* [expr.new], [expr.delete], [expr.typeid], [expr.dynamic.cast]: class and
   placement allocation functions with their deallocation when a constructor
   throws, null results, typeid of every kind of type,
   dynamic_cast to void and of a reference */
extern "C" int putchar(int);
static void number(int n)
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n >= 10)
        number(n / 10);
    putchar('0' + n % 10);
}
static void P(const char *f, int a = 0, int b = 0)
{
    for (; *f; f++) {
        if (*f == '%') {
            number(a);
            a = b;
            f++;
        } else {
            putchar(*f);
        }
    }
}
static void S(const char *s)
{
    P(s);
    putchar('\n');
}
static void S4(const char *a, const char *b, const char *c, const char *d = "")
{
    P(a);
    putchar(' ');
    P(b);
    putchar(' ');
    P(c);
    putchar(' ');
    S(d);
}
namespace std
{
using size_t = decltype(sizeof 0);
enum class align_val_t : size_t {};
struct nothrow_t {
    explicit nothrow_t() = default;
};
extern const nothrow_t nothrow;
class type_info
{
  public:
    virtual ~type_info();
    const char *name() const
    {
        return n;
    }
    bool operator==(const type_info &o) const
    {
        return n == o.n;
    }
    const char *n;

  private:
    type_info(const type_info &);
};
class exception
{
  public:
    exception()
    {
    }
    virtual ~exception() noexcept;
    virtual const char *what() const noexcept;
};
class bad_cast : public exception
{
  public:
    bad_cast()
    {
    }
    virtual ~bad_cast() noexcept;
};
class bad_typeid : public exception
{
  public:
    bad_typeid()
    {
    }
    virtual ~bad_typeid() noexcept;
};
class bad_alloc : public exception
{
  public:
    bad_alloc()
    {
    }
    virtual ~bad_alloc() noexcept;
};
} // namespace std
void *operator new(std::size_t, const std::nothrow_t &) noexcept;
inline void *operator new(std::size_t, void *p) noexcept
{
    return p;
}

struct B {
    virtual ~B()
    {
    }
};
struct C : B {
    int x = 4;
};
struct D2 : B {};
enum Q { q };
void ff() noexcept;
struct Al {
    int i;
    Al() : i(1)
    {
    }
    ~Al()
    {
        S("~Al");
    }
};
struct O {
    static void *operator new(std::size_t n, int k)
    {
        P("new %d\n", k);
        return ::operator new(n);
    }
    static void operator delete(void *p, int k)
    {
        P("del %d\n", k);
        ::operator delete(p);
    }
    static void operator delete(void *p)
    {
        S("usual");
        ::operator delete(p);
    }
    O(bool t)
    {
        if (t)
            throw 1;
    }
};
int main()
{
    C c;
    B &b = c;
    B *p = &c;
    P("%d %d\n", typeid(b).n == typeid(C).n, typeid(p).n == typeid(B *).n);
    S4(typeid(int).name(), typeid(Q).name(), typeid(ff).name(),
       typeid(int **).name());
    S4(typeid(void **).name(), typeid(const int *).name(), typeid(int[3]).name());
    P("%d\n", dynamic_cast<C *>(p)->x);
    P("%d\n", dynamic_cast<D2 *>(p) == 0);
    P("%d\n", dynamic_cast<void *>(p) == &c);
    try {
        dynamic_cast<D2 &>(b);
    } catch (std::bad_cast &) {
        S("bad_cast");
    }
    Al *a = new Al;
    P("0\n");
    delete a;
    a = new Al[2];
    delete[] a;
    try {
        new (5) O(true);
    } catch (int) {
        S("c");
    }
    delete new (6) O(false);
    char buf[sizeof(C)];
    C *pc = new (buf) C;
    pc->~C();
    int *pi = new (std::nothrow) int;
    delete pi;
}
