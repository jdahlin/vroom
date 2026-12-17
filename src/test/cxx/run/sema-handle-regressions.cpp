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
    if (by_size(0) != sizeof(int) || s.of() != sizeof(int))
        return 1;
    return address_of_vector == &v ? 0 : 2;
}
