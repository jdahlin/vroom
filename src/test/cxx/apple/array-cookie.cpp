// [abi:array-cookies] [impl.clang] Apple's arm64 cookie: the element's size,
// then the count, 16 bytes before the elements.
// CHECK: __Z4makel: str\tx\d+, \[x0\]\n\tstr\tx\d+, \[x0, #8\]\n(.*\n)*?\tadd\tx0, x0, #16
// CHECK: __Z7destroyP1A: \tsub\tx\d+, x\d+, #16\n
// CHECK: __Z7destroyP1A: \tldu?r\tx\d+, \[x\d+, #-?8\]\n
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
