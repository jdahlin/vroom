/* [impl.clang] Apple's arm64 constructors and destructors, base and complete
 * object, return this: x0 is set again after a call in the body.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fvir-verify
 * MATCH: __ZN1AC2Ei: bl\t__Z3usePv\n(.*\n)*?\t(mov|ldur|ldr)\tx0,
 * MATCH: __ZN1AC1Ei: bl\t__Z3usePv\n(.*\n)*?\t(mov|ldur|ldr)\tx0,
 * MATCH: __ZN1AD2Ev: bl\t__Z3usePv\n(.*\n)*?\t(mov|ldur|ldr)\tx0,
 * MATCH: __ZN1AD1Ev: bl\t__Z3usePv\n(.*\n)*?\t(mov|ldur|ldr)\tx0,
 */
void use(void *);

struct A {
    int x;
    A(int);
    ~A();
};

A::A(int v) : x(v)
{
    use(this);
}

A::~A()
{
    use(this);
}

void f()
{
    A a(1);
}
