/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_type_traits]: a pack expansion as a trait's argument, the
   deprecated __has_trivial_* traits, unique object representations and
   the reference-temporary traits */
template <class T, class... A>
constexpr bool constructible = __is_constructible(T, A...);
template <class T> constexpr bool trivial_destructor = __has_trivial_destructor(T);
template <class T> constexpr bool trivial_default = __has_trivial_constructor(T);
template <class T>
constexpr bool unique = __has_unique_object_representations(T);
template <class T, class U>
constexpr bool temporary = __reference_constructs_from_temporary(T, U);
template <class T, class U>
constexpr bool converted = __reference_converts_from_temporary(T, U);

struct Deleted {
    Deleted() = delete;
    ~Deleted() = delete;
};
struct Initialized {
    int x = 1;
};
struct Destroyed {
    ~Destroyed()
    {
    }
};
struct Base {
};
struct Derived : Base {
};

static_assert(constructible<int>);
static_assert(constructible<int, long>);
static_assert(!constructible<int, int, int>);

static_assert(trivial_destructor<int &>);
static_assert(trivial_destructor<int[]>);
static_assert(trivial_destructor<Deleted>);
static_assert(!trivial_destructor<void>);
static_assert(!trivial_destructor<int()>);
static_assert(!trivial_destructor<Destroyed>);

static_assert(trivial_default<const int>);
static_assert(trivial_default<int[]>);
static_assert(trivial_default<Deleted>);
static_assert(!trivial_default<int &>);
static_assert(!trivial_default<void>);
static_assert(!trivial_default<Initialized>);

static_assert(unique<int>);
static_assert(unique<char *[3]>);
static_assert(!unique<float>);
static_assert(!unique<void>);

static_assert(temporary<const int &, int>);
static_assert(temporary<int &&, long>);
static_assert(temporary<const int &, long &>);
static_assert(temporary<const Base &, Derived>);
static_assert(!temporary<const Base &, Derived &>);
static_assert(!temporary<int, int>);
static_assert(!temporary<const int &, int &>);
static_assert(!temporary<int &, int>);
static_assert(converted<const int &, short>);

int main()
{
    return constructible<int, short> && !temporary<int &&, int &&> ? 0 : 1;
}

/* [expr.prim.req]/2: a requirement's expression is unevaluated, so the
   body of a function it names is not instantiated */
template <class T> struct Never {
    static const bool value = false;
};
template <class T> T &&stand_in(int);
template <class T> auto declared() -> decltype(stand_in<T>(0))
{
    static_assert(Never<T>::value, "instantiated");
    return stand_in<T>(0);
}
template <class F, class T>
concept castable = requires { static_cast<T>(declared<F>()); };
static_assert(castable<int, long>);
