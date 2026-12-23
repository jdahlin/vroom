/* what a class is by its subobjects' special members, asked in each way the
   language has: [class.dtor]/9 and [temp.param]/7 (a defaulted constexpr
   destructor), [except.spec]/8 (a provided destructor's exception
   specification), [basic.types]/10.5 (a defaulted default constructor that
   is not constexpr) */
/* cxx-run-flags: -std=c++20 -fsema2 -Wno-deprecated-builtins */
struct A {
    int x;
    constexpr ~A() {}
};
struct Defaulted {
    A a;
    ~Defaulted() = default;
};
struct Implicit {
    A a;
};
template <Defaulted v> int first()
{
    return v.a.x;
}
template <Implicit v> int second()
{
    return v.a.x;
}

struct Throws {
    ~Throws() noexcept(false) {}
};
struct Provided {
    Throws t;
    ~Provided() {}
};
struct Quiet {
    Throws t;
    ~Quiet() noexcept {}
};
struct Trivial {
    ~Trivial() noexcept(false) = default;
};
struct HoldsTrivial {
    Trivial t;
};
struct ProvidedTrivial {
    Trivial t;
    ~ProvidedTrivial() {}
};
static_assert(!__is_nothrow_destructible(Provided) && !noexcept(Provided()));
static_assert(__is_nothrow_destructible(Quiet) && noexcept(Quiet()));
static_assert(!__is_nothrow_destructible(Trivial) && noexcept(Trivial()));
static_assert(!__is_nothrow_destructible(HoldsTrivial) &&
              noexcept(HoldsTrivial()));
static_assert(!__is_nothrow_destructible(ProvidedTrivial) &&
              !noexcept(ProvidedTrivial()));

struct L {
    constexpr L(int) {}
    L();
};
struct AnyArguments {
    template <class... T> constexpr AnyArguments(T...) {}
};
struct Member {
    L l;
    Member() = default;
    Member(int);
};
struct Base : L {
    Base() = default;
    Base(int);
};
class Private {
    L l;
};
struct Initialized {
    L l = L(1);
    Initialized() = default;
    Initialized(int);
};
struct OfTemplate {
    AnyArguments l;
    OfTemplate() = default;
    OfTemplate(int);
};
struct Inherits : L {
    using L::L;
};
union Union {
    L l;
    int i;
    Union() = default;
    Union(int);
};
static_assert(!__is_literal_type(Member) && !__is_literal_type(Base) &&
              !__is_literal_type(Private));
static_assert(__is_literal_type(Initialized) && __is_literal_type(OfTemplate) &&
              __is_literal_type(Inherits) && __is_literal_type(Union));

struct Empty {};
struct Left : Empty {};
struct Right : Empty {};
struct Twice : Left, Right {};
struct Chain : Left {};
static_assert(!__is_standard_layout(Twice) && __is_standard_layout(Chain));

/* a lambda's body, instantiated in the class's initializer, has its `this` */
struct S {
    int x = 3;
    int y = [this](auto v) { return x + v; }(4);
};

int main()
{
    S s;
    return first<Defaulted{{2}}>() - 2 + second<Implicit{{5}}>() - 5 + s.y - 7;
}
