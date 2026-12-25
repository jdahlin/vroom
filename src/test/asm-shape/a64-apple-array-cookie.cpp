/* [abi:array-cookies] [impl.clang] Apple's arm64 cookie: the element's size,
 * then the count, at the start of the allocation.  Of a class aligned to more
 * than 16 that is not right before the elements, where Itanium's count is.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z4makel: \tadd\tx0, x0, #16\n\tmovz?\tx\d+, #(0xc|12)\n\tstur\tx\d+, \[x0, #-16\]\n\tstur\tx\d+, \[x0, #-8\]\n
 * MATCH: __Z7destroyP1A: \tsub\tx\d+, x\d+, #16\n
 * MATCH: __Z7destroyP1A: \tldu?r\tx\d+, \[x\d+, #-?8\]\n
 * MATCH: __Z9make_widel: \tadd\t(x\d+), x0, #32\n(?:.*\n)*?\tstur\tx\d+, \[\1, #-32\]\n\tstur\tx\d+, \[\1, #-24\]\n
 * MATCH: __Z12destroy_wideP4Wide: \tsub\tx\d+, x\d+, #32\n
 * MATCH: __Z12destroy_wideP4Wide: \tldu?r\tx\d+, \[x\d+, #-24\]\n
 */
struct A {
    int x[3];
    ~A();
};

A *make(long n)
{
    return new A[n];
}

void destroy(A *p)
{
    delete[] p;
}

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
