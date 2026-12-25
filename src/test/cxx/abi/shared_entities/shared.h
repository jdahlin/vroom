/* what two translation units share, and what each has of its own
   ([basic.def.odr]/13, [basic.link]): a type local to an inline function is one
   type in both ([impl.clang] VisibleNoLinkage), so a template's specialization
   for it is one entity, initialized once; a variable template declared static,
   and a closure in its initializer, are each unit's */
#ifndef SHARED_H
#define SHARED_H

namespace std
{
class type_info;
}

int next();

inline auto record()
{
    struct Local {
        int value = next();
    };
    return Local();
}
inline auto adder()
{
    return [](int n) { return n + 1; };
}
using Local = decltype(record());
using Adder = decltype(adder());

struct Holder {
    template <class T> static inline T member{};
};
template <class T> T variable{};

template <class F> int once(F f)
{
    static int first = next();
    return f(first);
}
inline int guarded()
{
    return once([](int n) { return n; });
}

/* explicitly instantiated in one unit, implicitly in the other */
struct Text {
    Text() : value(next() + 100) {}
    int value;
};
template <class F> const Text &named(F)
{
    static Text text;
    return text;
}

template <class F> int run(F f)
{
    return f(1);
}
template <auto function> int count()
{
    static int calls = 0;
    return ++calls;
}

template <class T> static int own = UNIT;
template <class T> static auto own_closure = [](T n) { return n + UNIT; };
template <class T> static int (*own_function)(T) = [](T n) { return n + UNIT; };
template <class T> int partial = 0;
template <class T> static int partial<T *> = UNIT;

template <class T> auto partial_closure = 1;
template <class T>
static auto partial_closure<T *> = [](T n) { return n + UNIT; };

/* a friend of a specialization for a type of an unnamed namespace */
template <class T> struct Iterator {
    T of;
    friend int read(Iterator i) { return i.of.value; }
    friend int counted(Iterator)
    {
        static int calls = UNIT;
        return ++calls;
    }
};
namespace
{
struct OfUnit {
    int value = UNIT;
};

} // namespace

/* the type information of an enumeration local to a function each unit has of
   its own */
static auto kind()
{
    enum Kind { First };
    return First;
}
inline const void *address_of(const std::type_info &type) { return &type; }

namespace
{
/* closures in the initializers of members and of an inline variable: their
   names hold the unnamed namespace, so each unit keeps its own */
struct Closures {
    int (*member)(int) = [](int n) { return n + UNIT; };
    static inline auto shared = [](int n) { return n + UNIT + 1; };
};
inline auto inline_closure = [](int n) { return n + UNIT + 2; };
template <class F> int apply(F f)
{
    static int calls = 0;
    return f(++calls);
}
inline int closures()
{
    return Closures().member(0) * 10000 + apply(Closures::shared) * 100 +
           apply(inline_closure);
}
} // namespace

/* the same static member in a class both units share: one closure type */
struct SharedClosure {
    static inline auto shared = [](int n) { return n + 1; };
};
template <class F> int applied(F f)
{
    static int calls = 0;
    return f(++calls);
}

int member_in_callee();
int variable_in_callee();
int guarded_in_callee();
int count_in_callee();
int own_in_callee();
int own_closure_in_callee();
int own_function_in_callee();
int partial_in_callee();
int named_in_callee();
int partial_closure_in_callee();
int read_in_callee();
int counted_in_callee();
int closures_in_callee();
int shared_closure_in_callee();
const void *kind_in_callee();


/* a closure in the default argument of a lambda-expression's parameter: the
   inline function's, so one n */
inline int argument_closure()
{
    auto l = [](int x = [] {
        static int n;
        return ++n;
    }()) { return x; };
    return l();
}
int argument_closure_in_callee();
#endif
