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
/* the Microsoft ABI ignores [[no_unique_address]]: the closure takes a byte
   and three bytes of padding follow it, so the bytes are no comparison */
#ifdef _WIN32
static_assert(!__is_trivially_equality_comparable(holder), "holder");
#else
static_assert(__is_trivially_equality_comparable(holder), "holder");
#endif
static_assert(!__is_trivially_equality_comparable(decltype(make_lambda())),
              "closure alone");

int main()
{
    holder a{make_lambda(), 3}, b{make_lambda(), 3};
    if (!(a == b) || a.l() != 42)
        return 1;
    return 0;
}
