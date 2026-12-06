// clang folds __builtin_constant_p's operand and the arm its condition
// chooses: an integer 0 converted to a pointer is the null pointer.
constexpr bool BcpCall(int n)
{
    return __builtin_constant_p(static_cast<int *>(nullptr) != &n) ? true
                                                                  : false;
}
constexpr bool BcpCast(int n)
{
    return __builtin_constant_p((int *)n != &n) ? (int *)n != &n
                                                : (int *)n != &n;
}
static_assert(BcpCall(0));
static_assert(BcpCast(0));

int main()
{
    return 0;
}
