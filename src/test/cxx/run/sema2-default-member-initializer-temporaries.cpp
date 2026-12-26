/* cxx-run-flags: -std=c++20 -fexceptions -Wno-dangling */
/* [impl.clang] (and GCC): the temporaries that a default member initializer's
   own braced-init-list binds references to live until the constructor is
   left.  A std::initializer_list made of ({...}) has the array of the
   constructor's parameter, which ends with the full-expression
   ([dcl.init.list]/6) */
namespace std {
template <class E> class initializer_list {
    const E *first;
    decltype(sizeof 0) count;

  public:
    constexpr initializer_list() noexcept : first(nullptr), count(0) {}
    constexpr const E *begin() const noexcept { return first; }
    constexpr const E *end() const noexcept { return first + count; }
};
} // namespace std
extern "C" int printf(const char *, ...);

struct Loud {
    char name;
    Loud(char c) : name(c) {}
    Loud(const Loud &of) : name(of.name) { printf("copy "); }
    ~Loud() { printf("~%c ", name); }
};
using List = std::initializer_list<Loud>;

struct Holds {
    const Loud &loud;
};
struct Outer {
    Holds holds;
};
struct Listed {
    Holds h = {'a'};
    Holds g{'b'};
    Holds many[1] = {{'c'}};
    Outer o = {{'d'}};
    char seen;
    Listed() : seen(h.loud.name)
    {
        printf("body %c%c%c ", seen, g.loud.name, o.holds.loud.name);
    }
    Listed(int) : seen(0) { throw 1; }
    Listed(char) : h{*new Loud('n')} { printf("body %c ", h.loud.name); }
};
struct Tried {
    Holds h = {'t'};
    Tried()
    try {
        printf("body %c ", h.loud.name);
    } catch (...) {
    }
};
struct Sees {
    Sees(const Holds &h) { printf("see %c ", h.loud.name); }
    ~Sees() { printf("~Sees "); }
};
struct Implicit {
    Holds h = {'i'};
    Sees later{h};
};
struct Defaulted {
    Holds h = {'i'};
    Sees later{h};
    Defaulted() = default;
};
struct Derived : virtual Implicit {};
struct Throws {
    Throws() { throw 1; }
};
struct Unfinished {
    Holds h = {'i'};
    Sees later{h};
    Throws last;
};
template <class T> struct Template {
    T h = {'g'};
    Template() { printf("body %c ", h.loud.name); }
};
struct Written {
    Holds h = Holds{'w'};
    Written() { printf("body "); }
};
struct Copied {
    List list;
    Copied() : list({'l'}) { printf("body "); }
};

/* what a list lacks, and so a member's default member initializer makes:
   kept too, whether the list is a mem-initializer's, T{} or in another */
struct Lacks {
    Holds h = {'d'};
    char name = h.loud.name;
};
struct InMember {
    Lacks a;
    InMember() : a{} { printf("body %c ", a.h.loud.name); }
};
template <class T> struct Box {
    T value;
    Box() : value{} { printf("body %c ", value.h.loud.name); }
};
struct InWritten {
    Lacks a = Lacks{};
    InWritten() { printf("body %c ", a.h.loud.name); }
};
struct InNested {
    struct {
        Lacks a;
    } n[1];
    InNested() : n{{{}}} { printf("body %c ", n[0].a.h.loud.name); }
};
struct InBase : Lacks {
    InBase() : Lacks{} { printf("body %c ", h.loud.name); }
};
/* (each element's end with it) */
struct InArray {
    Lacks a[2];
    InArray() : a{} { printf("body %c%c ", a[0].name, a[1].name); }
};
template <class T> void made(int n)
{
    {
        T object;
    }
    printf("|made %d\n", n);
}

struct Value {
    int v;
};
struct Constant {
    struct Refers {
        const Value &value;
    } r = {Value{7}};
    int read;
    constexpr Constant() : read(0) { read = r.value.v; }
};
static_assert(Constant().read == 7);
struct ImplicitConstant {
    Constant::Refers r = {Value{7}};
    int read = r.value.v;
};
struct DefaultedConstant : ImplicitConstant {
    DefaultedConstant() = default;
};
constexpr int read_implicitly()
{
    ImplicitConstant one, two[2];
    DefaultedConstant three;
    return one.read + two[1].read + three.read;
}
static_assert(read_implicitly() == 21);
struct InConstant {
    ImplicitConstant one, many[2];
    int read;
    constexpr InConstant()
        : one{}, many{}, read(one.r.value.v + many[1].r.value.v)
    {
    }
};
static_assert(InConstant().read == 14);

int main()
{
    {
        Listed s;
        printf("|1\n");
    }
    try {
        Listed s(1);
    } catch (int) {
        printf("|2\n");
    }
    {
        Listed s('n');
        printf("|3\n");
    }
    {
        Tried s;
        printf("|4\n");
    }
    {
        Implicit s;
        printf("|5\n");
    }
    {
        Defaulted s;
        printf("|5b\n");
    }
    {
        Implicit s[2];
        printf("|5c\n");
    }
    delete new Implicit;
    printf("|5d\n");
    {
        Derived s;
        printf("|5e\n");
    }
    try {
        Unfinished s;
    } catch (int) {
        printf("|5f\n");
    }
    {
        Template<Holds> s;
        printf("|6\n");
    }
    {
        Written s;
        printf("|7\n");
    }
    {
        Copied s;
        printf("|8\n");
    }
    {
        List x({'x'});
        printf("|9\n");
    }
    {
        List x = List({'x'});
        printf("|10\n");
    }
    {
        List x{'x'};
        printf("|11\n");
    }
    made<InMember>(1);
    made<Box<Lacks>>(2);
    made<InWritten>(3);
    made<InNested>(4);
    made<InBase>(5);
    made<InArray>(6);
}
