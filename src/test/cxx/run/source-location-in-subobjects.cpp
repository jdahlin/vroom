/* cxx-run-flags: -std=c++20 */
/* [support.srcloc.cons]/2: a default argument used in a constructor names that constructor and its place: an implicit
   one its class, and an element without an initializer the list's closing brace ([impl.clang]) */
extern "C" int printf(const char *, ...);
namespace std
{
struct source_location {
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
    const __impl *at = nullptr;
    static consteval source_location current(decltype(__builtin_source_location()) p = __builtin_source_location())
    {
        source_location l;
        l.at = static_cast<const __impl *>(p);
        return l;
    }
    constexpr const char *function_name() const { return at->_M_function_name; }
    constexpr unsigned line() const { return at->_M_line; }
    constexpr unsigned column() const { return at->_M_column; }
};
}
struct Place {
    std::source_location l;
    Place(std::source_location l = std::source_location::current()) : l(l) {}
    Place(const Place &, std::source_location l = std::source_location::current()) : l(l) {}
};
static void show(const Place &p)
{
    printf("%s %d:%d\n", p.l.function_name(), (int)p.l.line(), (int)p.l.column());
}
namespace N
{
struct A {
    Place a, b;
};
template <class T> struct B {
    Place a;
    T t;
};
namespace
{
struct C {
    Place a;
};
}
}
struct Written {
    Place p = Place();
    int line = __builtin_LINE();
    Written();
};
Written::Written() {}
struct Defaulted {
    int line = __builtin_LINE();
    Defaulted();
    Place p;
};
Defaulted::Defaulted() = default;
struct Heir : Place {
    Heir(int);
};
Heir::Heir(int) {}
struct List {
    int a;
    Place p;
    Place q[2];
};
int main()
{
    N::A a, b(a);
    show(a.a), show(b.b);
    N::B<int> c, d(c);
    show(c.a), show(d.a);
    N::C e, f(e);
    show(e.a), show(f.a);
    Written g;
    show(g.p), printf("%d\n", g.line);
    Defaulted h;
    show(h.p), printf("%d\n", h.line);
    show(Heir(1));
    List i = {
        1
    };
    show(i.p), show(i.q[1]);
    return 0;
}
