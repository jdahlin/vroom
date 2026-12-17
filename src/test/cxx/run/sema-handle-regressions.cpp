// Inputs that reached a class handle with something that is no class, or that
// the move to handles changed: each is valid.
typedef int V __attribute__((vector_size(16)));
V v;
constexpr auto address_of_vector = &v;

// a parameter and a member in an unevaluated operand of an init-capture
int by_size(int a, int b = [n = sizeof(a)] { return int(n); }())
{
    return b;
}
struct Sizes {
    int x;
    int of(int n = [s = sizeof(x)] { return int(s); }()) { return n; }
};

// an array is not initialized from an array
struct Chars {
    char x[3];
};
static_assert(!__is_constructible(Chars, const char (&)[3]));

// an empty base's initializer is no element of a stored default argument
struct Empty {};
struct Based : Empty {
    int x;
};
int based(Based b = Based(Empty{}, 42))
{
    return b.x;
}

// a class in a lambda's body is in no init-capture of the default argument
struct Nested {
    int of(int n =
               [v = [] {
                   struct B {
                       int x;
                       int get()
                       {
                           return x;
                       }
                   };
                   return B{3}.get();
               }()] { return v; }())
    {
        return n;
    }
};

// a qualified member in an init-capture's unevaluated operand
struct Qualified {
    int x;
    int of(int n = [s = sizeof(Qualified::x)] { return int(s); }())
    {
        return n;
    }
};

// only a vector converts to a GNU vector
static_assert(!__is_convertible(int, V));

// an explicit noexcept argument leaves the pointer conversion in place
template <bool B, class R> R explicit_noexcept(R (*f)() noexcept(B))
{
    return f();
}
int never_throws() noexcept
{
    return 5;
}

// the implicit guides of a class with a base, beside an unrelated guide
template <class T> struct Other {};
struct Root {};
template <class T> struct Derived : Root {};
template <class T> Derived(Other<T>) -> Derived<T>;

int main()
{
    Derived<int> d;
    auto copy = Derived(d);
    (void)copy;
    Sizes s;
    Nested nested;
    Qualified qualified{0};
    if (based() != 42 || nested.of() != 3 || qualified.of() != sizeof(int) ||
        explicit_noexcept<false>(never_throws) != 5)
        return 3;
    if (by_size(0) != sizeof(int) || s.of() != sizeof(int))
        return 1;
    return address_of_vector == &v ? 0 : 2;
}
