// [impl.clang] __is_trivially_equality_comparable: a captureless lambda's
// closure as a [[no_unique_address]] member compares as nothing, so a class
// with a defaulted operator== over it and an int is trivially equality
// comparable, as clang's isCapturelessLambda rule has it.

auto make_lambda() { return [] { return 42; }; }

struct holder {
    [[no_unique_address]] decltype(make_lambda()) l;
    int i;
    bool operator==(const holder &) const = default;
};
static_assert(__is_trivially_equality_comparable(holder), "holder");
static_assert(!__is_trivially_equality_comparable(decltype(make_lambda())),
              "closure alone");

int main()
{
    holder a{make_lambda(), 3}, b{make_lambda(), 3};
    if (!(a == b) || a.l() != 42)
        return 1;
    return 0;
}
