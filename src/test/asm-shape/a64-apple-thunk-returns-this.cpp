/* Apple's arm64: a thunk to a complete object destructor returns `this` as
 * the destructor does ([abi:mangling-special-thunks]); the deleting one, whose
 * object is gone, returns nothing.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __ZThn16_N1DD1Ev: ^(?:.*\n)*?\tsubs?\tx\d+, x\d+, #16\n(?:.*\n)*?\tbl?\t__ZN1DD[12]Ev\n(?!(?:.*\n)*?\tmovz?\tx0, #0)
 * MATCH: __ZN1DD1Ev: (ldr|ldur|mov)\tx0, [^\n]*\n(?:.*\n)*?\tret\n
 * MATCH: __Z4bothR1D: \tbl\t__ZN1DD1Ev\n
 */
struct L {
    long l;
    virtual ~L();
};
struct R {
    long r;
    virtual ~R();
};
struct D : L, R {
    ~D() override;
};

D::~D()
{
}

void both(D &d)
{
    d.D::~D();
}
