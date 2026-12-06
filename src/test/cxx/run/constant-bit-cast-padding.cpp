/* cxx-run-flags: -std=c++20 */
// [bit.cast]/2: padding bit-cast to unsigned char is indeterminate; the
// result is a constant as long as it is not read.
struct pad {
    signed char x;
    int y;
};
struct bytes {
    signed char x;
    unsigned char p1, p2, p3;
    int y;
};

constexpr int sum()
{
    bytes b = __builtin_bit_cast(bytes, pad{1, 2});
    b.p1 = 0;
    return b.x + b.y + b.p1;
}
static_assert(sum() == 3);

int main()
{
    return 0;
}
