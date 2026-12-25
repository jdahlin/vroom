/* [abi:array-cookies] [impl.clang] Apple's arm64 cookie: the element's size,
 * then the count, 16 bytes before the elements.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z4makel: \tadd\tx0, x0, #16\n\tmovz?\tx\d+, #(0xc|12)\n\tstur\tx\d+, \[x0, #-16\]\n\tstur\tx\d+, \[x0, #-8\]\n
 * MATCH: __Z7destroyP1A: \tsub\tx\d+, x\d+, #16\n
 * MATCH: __Z7destroyP1A: \tldu?r\tx\d+, \[x\d+, #-?8\]\n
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
