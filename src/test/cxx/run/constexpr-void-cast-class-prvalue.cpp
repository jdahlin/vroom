// [expr.static.cast]/6: a class prvalue cast to void is a discarded-value
// expression; whether the whole is a constant is the evaluator's answer,
// not the operand's lack of a constant value.
struct NonTrivialDtor {
    constexpr NonTrivialDtor() = default;
    constexpr ~NonTrivialDtor() noexcept {}
};
static_assert(((void)NonTrivialDtor{}, true), "");
static_assert(((void)NonTrivialDtor(), true), "");
constexpr bool made = ((void)NonTrivialDtor{}, true);

int main()
{
    if (!made)
        return 1;
    return 0;
}
