/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_type_traits], [meta.unary.prop]: what a trait makes of its
   operands: an unrelated context, incomplete classes, variable length
   arrays, bit-fields, restrict and _BitInt */
extern "C" int printf(const char *, ...);

/* /9: "as if in a context unrelated to" the types: a friend's own access
   does not count */
void ask();
class Closed {
    Closed(const Closed &);
    Closed(int);
    operator int();
    void operator=(int);
    friend void ask();
};
void ask()
{
    static_assert(!__is_convertible(Closed, Closed));
    static_assert(!__is_constructible(Closed, const Closed &));
    static_assert(!__is_constructible(Closed, int));
    static_assert(!__is_constructible(int, Closed));
    static_assert(!__is_assignable(Closed &, int));
    static_assert(!__is_convertible(Closed, int));
}

/* [temp.inst]/5: an unevaluated operand instantiates no body */
template <int N> struct Counted {
    Counted(int)
    {
        int a[N];
        (void)a;
    }
};
static_assert(__is_convertible(int, Counted<-1>));

/* a conversion of an incomplete class is tried, an array of unknown bound
   asks for no complete element, a union for no answer it has not */
struct Later;
union Either;
struct From {
    From(Later);
};
static_assert(!__is_convertible(Later, Later));
static_assert(!__is_convertible(Later, From));
static_assert(!__is_nothrow_convertible(int, Later));
static_assert(__is_convertible(Later &, Later &));
static_assert(!__is_constructible(Later[]));
static_assert(!__is_assignable(Later[], Later[]));
static_assert(!__is_empty(Either) && !__is_polymorphic(Either));

/* [class.default.ctor]/3.2: nor is it trivial where a base has none */
struct OnlyInt {
    OnlyInt(int);
};
struct OfOnlyInt : OnlyInt {};
static_assert(!__is_trivial(OfOnlyInt) && !__is_pod(OfOnlyInt));
static_assert(!__has_trivial_constructor(OfOnlyInt));

/* [class.prop]/9: a deleted destructor is not user-provided */
struct Kept {
    int i;
    ~Kept() = delete;
};
static_assert(__builtin_is_implicit_lifetime(Kept));

/* [class.mem]/22: unnamed bit-fields are compared in their places */
struct First {
    int a : 5;
    int : 0;
};
struct Second {
    int : 0;
    int a : 5;
};
struct Third {
    int b : 5;
    int : 0;
};
static_assert(__is_layout_compatible(First, Third));
static_assert(!__is_layout_compatible(First, Second));

/* reference_constructs_from_temporary: direct-initialization, of a
   prvalue */
struct Explicit {
    operator int();
    explicit operator int &();
};
struct Fixed {
    Fixed(Fixed &&) = delete;
};
struct FromFixed {
    FromFixed(Fixed);
};
static_assert(!__reference_constructs_from_temporary(const int &, Explicit));
static_assert(__reference_converts_from_temporary(const int &, Explicit));
static_assert(__reference_constructs_from_temporary(FromFixed &&, Fixed));
static_assert(__reference_converts_from_temporary(int &&, const int));
static_assert(!__reference_constructs_from_temporary(void (&&)(), void()));

/* [ext:gnu_restrict], [ext:clang_bit_int] */
static_assert(__is_same(__remove_restrict(int *__restrict), int *));
static_assert(__is_same(__decay(int *const __restrict), int *));
static_assert(__is_same(__remove_cv(int *const __restrict), int *__restrict));
static_assert(__is_same(__make_signed(const unsigned _BitInt(65)),
                        const _BitInt(65)));
static_assert(__is_same(__make_unsigned(_BitInt(7)), unsigned _BitInt(7)));
static_assert(__is_aggregate(_Complex double));

/* [ext:clang_vla] */
int variable(int n)
{
    int a[n];
    using V = decltype(a);
    return __is_array(V) + 2 * __is_scalar(V) + 4 * __is_same(V, int *) +
           8 * __is_object(V) + 16 * __is_convertible(V, int *);
}

int main()
{
    printf("%d\n", variable(3));
}
