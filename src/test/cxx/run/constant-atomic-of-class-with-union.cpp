/* cxx-run-flags: -std=c++20 */
/* [expr.const], [ext:clang_atomic]: an _Atomic object of a class that holds a union, as std::atomic<std::optional<bool>>
   does, initialized by a constant: alone, in an array and among other members */
extern "C" int printf(const char *, ...);
struct Maybe {
    union {
        char none;
        bool value;
    };
    bool has;
    constexpr Maybe() : none(0), has(false) {}
    constexpr Maybe(bool b) : value(b), has(true) {}
};
constexpr Maybe same(Maybe m)
{
    return m;
}
struct Atomic {
    _Atomic(Maybe) held;
    constexpr explicit Atomic(Maybe m) : held(same(m)) {}
};
static Atomic empty{Maybe()};
constinit Atomic full{Maybe(true)};
constinit _Atomic(Maybe) plain = Maybe(true);
constinit Atomic several[2]{Atomic{Maybe()}, Atomic{Maybe(true)}};
struct Mixed {
    int before;
    Atomic atomic;
    Maybe after;
};
constinit Mixed mixed{1, Atomic{Maybe(true)}, Maybe(false)};
static void show(const char *what, Maybe m)
{
    printf("%s %d %d\n", what, m.has, m.has && m.value);
}
int main()
{
    show("empty", __c11_atomic_load(&empty.held, 5));
    show("full", __c11_atomic_load(&full.held, 5));
    show("plain", __c11_atomic_load(&plain, 5));
    show("first", __c11_atomic_load(&several[0].held, 5));
    show("second", __c11_atomic_load(&several[1].held, 5));
    show("mixed", __c11_atomic_load(&mixed.atomic.held, 5));
    show("after", mixed.after);
}
