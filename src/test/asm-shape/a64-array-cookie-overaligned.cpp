/* [abi:array-cookies]: the count is right before the elements, whatever the
 * padding in front of it is (Apple's is at the start of the allocation:
 * a64-apple-array-cookie.cpp).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: _Z9make_widel: \tadd\t(x\d+), x0, #32\n(?:.*\n)*?\tstur\tx\d+, \[\1, #-8\]\n
 * MATCH: _Z12destroy_wideP4Wide: \tldu?r\tx\d+, \[x\d+, #-8\]\n
 */
struct alignas(32) Wide {
    char x;
    ~Wide();
};

Wide *make_wide(long n)
{
    return new Wide[n];
}

void destroy_wide(Wide *p)
{
    delete[] p;
}
