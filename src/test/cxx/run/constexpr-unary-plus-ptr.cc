// [expr.unary.op]/7: unary + on a pointer in a constant expression returns
// the pointer value.

void fn() {}
constexpr void (*p)() = &fn;
static_assert(+p != nullptr);
constexpr void (*q)() = nullptr;
static_assert(+q == nullptr);

int main() { return 0; }
