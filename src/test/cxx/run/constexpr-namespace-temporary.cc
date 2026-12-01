// [class.temporary]: a temporary aggregate passed to a constexpr call in a
// namespace-scope constexpr variable initializer is evaluated at compile time.

struct Pair {
    int a;
    int b;
};

constexpr int sum(const Pair &p) { return p.a + p.b; }

static constexpr int total = sum({19, 23});

int main() { return total == 42 ? 0 : 1; }
