// [expr.eq]/4: equality comparison of non-virtual pointer-to-member constants.

struct S {
    void a() {}
    void b() {}
    int x = 0;
    int y = 0;
};

template <void (S::*fn)()> constexpr bool is_a_or_b() {
    return fn == &S::a || fn == &S::b;
}

static_assert(is_a_or_b<&S::a>());
static_assert(is_a_or_b<&S::b>());
static_assert(&S::a != &S::b);
static_assert(&S::x == &S::x);
static_assert(&S::x != &S::y);
static_assert(static_cast<int S::*>(nullptr) == nullptr);
static_assert(&S::x != nullptr);

int main() { return 0; }
