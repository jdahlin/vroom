/* vtest-expect exit=0
   [impl.clang]: memcpy between pointers to void in a constant expression,
   where nothing before has asked whether the objects' class is trivially
   copyable: each context below has a class of its own */
constexpr void copy(void *to, const void *from, unsigned long n)
{
    __builtin_memcpy(to, from, n);
}

#define OBJECTS(NAME)                                                          \
    struct NAME {                                                              \
        int a, b;                                                              \
    };                                                                         \
    constexpr int of##NAME(int n)                                              \
    {                                                                          \
        NAME from{1, n}, to{};                                                 \
        copy(&to, &from, sizeof from);                                         \
        return to.b;                                                           \
    }

/* an initializer that is constant all the same ([basic.start.static]/3): the
   one before it reads the value */
extern int late;
int early = late;
OBJECTS(Global)
int late = ofGlobal(9);

OBJECTS(Constexpr)
constexpr int constexpr_variable = ofConstexpr(2);

OBJECTS(Constinit)
constinit int constinit_variable = ofConstinit(3);

OBJECTS(Asserted)
static_assert(ofAsserted(4) == 4);

OBJECTS(Immediate)
consteval int immediate(int n) { return ofImmediate(n); }

OBJECTS(Bound)
int array[ofBound(5)];

OBJECTS(Argument)
template <int N> struct Holder {
    static constexpr int value = N;
};

OBJECTS(Enumerator)
enum { enumerator = ofEnumerator(7) };

OBJECTS(Condition)
OBJECTS(Label)
OBJECTS(Explicit)
struct Conditional {
    explicit(ofExplicit(0) == 0) Conditional(int) {}
};
OBJECTS(StaticLocal)
OBJECTS(Dependent)
template <int N> constexpr int dependent = ofDependent(N);

/* the call in the function itself, the pointers its variables */
struct Named {
    int a, b;
};
constexpr int through_variables()
{
    Named from{1, 2}, to{};
    void *destination = &to;
    const void *source = &from;
    __builtin_memcpy(destination, source, sizeof from);
    return to.b;
}
constexpr int named = through_variables();

/* one that is not trivially copyable is not copied */
struct Owner {
    int a;
    constexpr Owner(int x) : a(x) {}
    constexpr Owner(const Owner &o) : a(o.a) {}
};
constexpr bool copies_owner()
{
    Owner from(1), to(2);
    copy(&to, &from, sizeof from);
    return true;
}
template <bool> struct Constant {};
template <class T>
concept Copied = requires { typename Constant<(T::check(), true)>; };
struct Check {
    static constexpr bool check() { return copies_owner(); }
};
static_assert(!Copied<Check>);

int static_local()
{
    static int value = ofStaticLocal(11);
    return value;
}

int main()
{
    if (early != 9 || late != 9)
        return 1;
    if (constexpr_variable != 2 || constinit_variable != 3)
        return 2;
    if (immediate(6) != 6)
        return 3;
    if (sizeof array != 5 * sizeof(int) || Holder<ofArgument(6)>::value != 6)
        return 4;
    if (enumerator != 7)
        return 5;
    if constexpr (ofCondition(8) != 8)
        return 6;
    switch (early) {
    case ofLabel(9):
        break;
    default:
        return 7;
    }
    if (static_local() != 11 || dependent<12> != 12 || named != 2)
        return 8;
    if (__is_convertible(int, Conditional))
        return 9;
    return 0;
}
