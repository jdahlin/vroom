// [ext:gnu_conditional_omitted] GNU binary conditional operator (a ?: c)
// evaluates its first operand only once in constant evaluation.
constexpr int once() {
    int i = 0;
    int r = (++i ?: 99);
    return r * 10 + i;
}
static_assert(once() == 11);

constexpr int last_nonzero(const int *p, const int *q) {
    return p != q ? (last_nonzero(p + 1, q) ?: *p) : 0;
}
constexpr int arr[25] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                         0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};
static_assert(last_nonzero(arr, arr + 25) == 2);
