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

/* a pointer to void designates the object that the pointer it was converted
   from does: a member, an array, a base class, or the whole */
struct Pair {
    int k, i;
};
struct Nested {
    int before;
    Pair pair;
    int array[3];
    Pair pairs[2];
};
struct Derived : Pair {
    int own;
};
extern int late_member;
int early_member = late_member;
constexpr int copied_member()
{
    Pair from{1, 2}, to{};
    copy(&to.i, &from.i, sizeof from.i);
    return to.i;
}
int late_member = copied_member();

constexpr bool copies_parts()
{
    Nested from{1, {2, 3}, {4, 5, 6}, {{7, 8}, {9, 10}}}, to{};
    copy(&to.pair, &from.pair, sizeof from.pair);
    if (to.before || to.pair.k != 2 || to.pair.i != 3 || to.array[0])
        return false;
    copy(&to.array, &from.array, sizeof from.array);
    copy(to.array + 1, from.array, 2 * sizeof(int));
    if (to.array[0] != 4 || to.array[1] != 4 || to.array[2] != 5)
        return false;
    copy(&to.pairs[0].i, &from.pairs[1].k, sizeof(int));
    if (to.pairs[0].k || to.pairs[0].i != 9 || to.pairs[1].k)
        return false;
    copy(to.pairs, from.pairs, sizeof from.pairs);
    return to.pairs[0].i == 8 && to.pairs[1].i == 10;
}
static_assert(copies_parts());

constexpr bool copies_rows()
{
    Pair from[2][2] = {{{1, 2}, {3, 4}}, {{5, 6}, {7, 8}}}, to[2][2] = {};
    copy(to[0], from[1], sizeof from[1]);
    if (to[0][0].k != 5 || to[0][1].i != 8 || to[1][0].k)
        return false;
    copy(to, from, sizeof from);
    return to[0][0].k == 1 && to[1][1].i == 8;
}
static_assert(copies_rows());

constexpr bool copies_base()
{
    Derived from{{1, 2}, 3}, to{};
    copy(static_cast<Pair *>(&to), static_cast<Pair *>(&from), sizeof(Pair));
    if (to.i != 2 || to.own)
        return false;
    copy(&to.own, &from.own, sizeof from.own);
    return to.own == 3;
}
static_assert(copies_base());

/* two pointers to one place, of an object and of its first member */
constexpr bool copies_both()
{
    Pair from{1, 2}, to{}, second{};
    void *whole = &to, *first = &second.k;
    const void *all = &from, *one = &from.k;
    __builtin_memcpy(whole, all, sizeof from);
    __builtin_memcpy(first, one, sizeof from.k);
    return to.i == 2 && second.k == 1 && !second.i;
}
static_assert(copies_both());

/* the first member alone, or a part of the whole, is no object to copy */
struct PastMember {
    static constexpr bool check()
    {
        Pair from{1, 2}, to{};
        copy(&to.k, &from.k, sizeof from);
        return true;
    }
};
struct PartOfWhole {
    static constexpr bool check()
    {
        Pair from{1, 2}, to{};
        copy(&to, &from, sizeof from.k);
        return true;
    }
};
static_assert(!Copied<PastMember> && !Copied<PartOfWhole>);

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
    if (early_member != 2 || late_member != 2)
        return 10;
    return 0;
}
