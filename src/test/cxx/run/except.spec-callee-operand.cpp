/* [except.spec]/6: a call through a pointer to a non-throwing function is
   potentially-throwing when the expression that gives the pointer is, or
   an argument */
extern "C" int printf(const char *, ...);

struct M {
    M() {}
};
struct Pointer {
    void (*f)() noexcept;
};
struct Throwing : Pointer {
    Throwing() : Pointer{} {}
};
struct Destroyed : Pointer {
    ~Destroyed() noexcept(false) {}
};
struct Taken {
    M m;
    void (*f)(Taken) noexcept;
};

static_assert(noexcept(Pointer().f()));
static_assert(!noexcept(Throwing().f()));
static_assert(!noexcept(Destroyed().f()));
static_assert(!noexcept(Taken().f(Taken())));

int main()
{
    printf("%d %d %d %d\n", noexcept(Pointer().f()), noexcept(Throwing().f()),
           noexcept(Destroyed().f()), noexcept(Taken().f(Taken())));
}
