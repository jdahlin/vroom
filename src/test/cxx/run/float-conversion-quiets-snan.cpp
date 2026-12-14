// A conversion between floating types quiets a signaling NaN, in a constant
// expression too (the payload is kept).
static_assert(!__builtin_issignaling((double)__builtin_nansf("")));
static_assert(!__builtin_issignaling((long double)__builtin_nansf("")));
static_assert(!__builtin_issignaling((long double)__builtin_nans("")));
static_assert(!__builtin_issignaling((float)__builtin_nans("")));
static_assert(!__builtin_issignaling((float)__builtin_nansl("")));
static_assert(__builtin_issignaling(__builtin_nansf("")));

int main()
{
    if (__builtin_issignaling((double)__builtin_nansf("")) ||
        __builtin_issignaling((long double)__builtin_nansf("")))
        return 1;
    return 0;
}
