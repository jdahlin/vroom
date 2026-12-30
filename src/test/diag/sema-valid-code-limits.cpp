/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* what stays ill-formed beside code that was wrongly rejected:
   [namespace.udir], [temp.param]/14, [expr.prim.lambda.capture]/8,
   [expr.static.cast] */
using namespace nope;
template <class... T> struct A {
    template <class... U, class V> struct B {};
};
int captured()
{
    int n = 3;
    int k = 4;
    auto l = [] { return n; };
    const int c = k;
    auto m = [] { return c; };
    return l() + m();
}
template <bool B> int instantiated(int z)
{
    const int c1 = B ? 100 : z;
    const int c = c1;
    return [] { return c; }();
}
int i = instantiated<true>(1), j = instantiated<false>(1);
struct P {};
struct Q {};
Q *q(P *p)
{
    return static_cast<Q *>(p);
}
/* [class.access]: a specialization that the member is not one of; an
   inaccessible virtual base class that its base destroys; a deduction guide of
   a class that is no friend; [dcl.type.elab]; [dcl.fct.def.default]/1 */
template <class T> struct Named {
    int f()
    {
        Named<int> a;
        return a.g();
    }

  private:
    int g()
    {
        return 1;
    }
};
template struct Named<char>;
struct Destroyed {
    ~Destroyed();
};
class Inherits : virtual Destroyed {
};
class Outer : public Inherits {
};
Outer outer;
template <class T> class Holder {
    using type = T;
};
template <class T> struct Guided {
    Guided(T, typename Holder<T>::type);
};
Guided guided(1, 1);
struct Tagged {
    int X;
};
template <class T> void elaborated()
{
    struct T::X x;
}
template void elaborated<Tagged>();
template <class T> struct Defaulted {
    Defaulted(int);
};
template <> Defaulted<int>::Defaulted(int) = default;

/* [expr.type.conv]/2 */
typedef int Pair[2];
int *array_value = Pair();

/* [class.abstract]/2: nothing overrides it in this instantiation */
struct Pure {
    virtual void foo() = 0;
};
template <typename T> struct Nothing {
};
template <typename T> struct Abstract : Nothing<T>, Pure {
    void make()
    {
        Abstract made;
    }
};
void make_abstract(Abstract<int> *a)
{
    a->make();
}

/* [expr.prim.lambda.capture]/8: no reference in this instantiation */
int global;
template <typename T> void capture_none()
{
    T local = global;
    auto f = [] { local++; };
}
template void capture_none<int>();

/* [namespace.udecl]/14: of C++ language linkage */
namespace linkage {
extern "C" int with_c;
}
using linkage::with_c;
int with_c = 0;

/* [temp.deduct.call]/6.2: no member of the set matches */
template <typename T> void takes(void (*)(T));
int returns(char);
long returns(int);
void no_match()
{
    takes(returns);
}

/* [class.mem]/14: the class of a specialization is incomplete */
template <typename> struct Itself {
    Itself member;
};
Itself<int> itself;

/* [expr.dynamic.cast]/2, [conv.ptr]/3 */
struct Left : Pure {
};
struct Right : Pure {
};
struct Both : Left, Right {
};
Pure &one_of_two(const Both &c, Both &b)
{
    (void)dynamic_cast<Both &>(c);
    return dynamic_cast<Pure &>(b);
}

/* [temp.names]/4 */
template <typename A> struct Dependent : Nothing<A> {
    typename Dependent::Inner<A>::type member;
};

/* [ext:clang_structured_binding_attributes]: what appertains to no structured
   binding; P2169R4: _ again where only automatic variables may be */
struct AttributedPair {
    int first, second;
};
void attributed_bindings(AttributedPair p)
{
    auto [a alignas(8), b] = p;
    auto [c [[no_unique_address]], d] = p;
}
int counted();
void placeholder_again(int _)
{
    int _;
}
void placeholder_static()
{
    if (int _ = counted()) {
        static int _;
    }
}
void placeholder_handler(int _)
try {
} catch (...) {
    int _;
}

/* [expr.ref]/7: a member of an object of the base class that is there twice */
struct TwiceBase {
    int member;
    static int shared;
};
struct TwiceLeft : TwiceBase {};
struct TwiceRight : TwiceBase {};
struct Twice : TwiceLeft, TwiceRight {};
void through_twice(Twice t)
{
    t.TwiceBase::shared = 1;
    t.TwiceBase::member = 1;
}
/* [class.local]/1: known once `T` is no reference */
template <class T> void local_use(T value)
{
    struct Local {
        static void f()
        {
            value++;
        }
    };
    Local::f();
}
void uses_local()
{
    local_use<int>(1);
}
/* [over.load]/2.2: one signature, whatever the object's qualifiers */
struct OneStatic {
    template <class T> int f(T) const;
    template <class T> static int f(T);
};
/* [dcl.link]/2 */
extern u8"D" {
}
/* [ext:gnu_attributes]: what appertains to no using-directive */
namespace empty
{
}
using namespace empty __attribute__((using_if_exists));
/* [ext:clang_musttail] */
long returns_long(int *);
int no_tail(int *p)
{
    [[clang::musttail]] return returns_long(p);
}
/* [impl.clang]: a reference to another type than the parameter's */
namespace std
{
template <class T> T &move(T);
}
void unsupported_move(int i)
{
    std::move(i);
}
/* [over.over]/4: the member the type chooses is not static */
struct Mixed {
    void o(char);
    static void o(int);
} mixed;
void (&not_static)(char) = mixed.o;
/* [class.member.lookup]: neither base is virtual */
struct Converts {
    operator int() const;
};
struct ConvertsToo : Converts {
    operator int() const;
};
struct BothConvert : ConvertsToo, Converts {
};
int both_convert(const BothConvert &b)
{
    return b;
}
/* CWG61: no pointer to an overloaded function named through an object */
struct Shared {
    static void f();
    static void f(int);
} shared;
void (*address_of_named)() = &shared.f;
void (*named_alone)() = shared.f;
