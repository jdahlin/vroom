// [class.copy.assign]/9, [class.member.lookup]: a derived class's implicit
// assignment calls its base's defaulted const B& / B&& operators, never the
// base's user-provided operator=(B&), which the implicit one hides
extern "C" int printf(const char *, ...);
static int user_calls;
struct B {
    int v = 0;
    B &operator=(const B &) = default;
    B &operator=(B &) { user_calls++; return *this; }
    B &operator=(B &&) = default;
};
struct D : B { int w = 0; };
static_assert(__has_trivial_assign(D), "");
static_assert(__is_trivially_assignable(D, D &), "");
static_assert(!__is_trivially_assignable(B, B &), "");
int main()
{
    D a, b;
    b.v = 3;
    b.w = 4;
    a = b;
    D c;
    c = static_cast<D &&>(a);
    printf("%d %d %d\n", c.v, c.w, user_calls);
    if (c.v != 3 || c.w != 4 || user_calls)
        return 1;
    return 0;
}
