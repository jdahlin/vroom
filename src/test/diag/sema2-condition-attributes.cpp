/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_diagnose_if], [ext:gnu_attributes]: conditions that name members,
   that a call decides on its object, or that no call changes */
#define diagnose(...) __attribute__((diagnose_if(__VA_ARGS__, "error")))
#define enable(...) __attribute__((enable_if(__VA_ARGS__, "off")))

struct Size {
    int n;
    constexpr Size(int n) : n(n) {}
    void take() const diagnose(this->n > limit, "too large");
    void operator+(int) const diagnose(n == 0, "nothing to add to");
    void operator=(int) const diagnose(n == 1, "assigned");
    operator bool() const diagnose(n == 2, "converted");
    static constexpr int limit = 8;
};

void members(Size unknown)
{
    constexpr Size zero = 0, one = 1, two = 2, nine = 9;
    one.take();
    nine.take();
    unknown.take();
    one + 1;
    zero + 1;
    two = 1;
    one = 1;
    bool a = one, b = two;
}

template <int N> int never() diagnose(N == 0, "never zero") { return N; }
int (*fine)() = never<1>;
int (*wrong)() = never<0>;

void closures()
{
    auto f = [](int i) diagnose(i, "not nil") {};
    f(0);
    f(1);
}

template <bool... Each> void packs()
{
    ([]() diagnose(Each, "one is set") {}(), ...);
    []() diagnose(Each, "unexpanded") {}();
}
template void packs<false, true>();

int even(int n) enable(n % 2 == 0);
template <int N> int in_template() { return even(N) + even(4); }

struct Open {
    bool b;
    void early(Open o) enable(o.b);
    void in_exception(Open o) noexcept(noexcept(o.b));
};

/* a member of the class being defined: not in its own declarations */
template <class T> concept Has = requires(T t) { t.x; };
struct Defining {
    int x;
    static Defining &one();
    char size[sizeof(one().x)];
    static constexpr bool by_concept = Has<Defining>;
    static auto trailing(Defining d) -> decltype(d.x);
    int later() { return one().x; }
};

struct Two {
    void f(int n) enable(n == 0);
};
void Two::f(int n) enable(n == 1) {}
void call(Two t)
{
    t.f(0);
    t.f(1);
}

int here(int line = __builtin_LINE()) enable(line == 1000);
int at_another_line = here();
#line 1000
int at_1000 = here();
