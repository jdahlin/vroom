// [abi:mangling-special-thunks], [abi:mangling-special-ctor-dtor]: thunks and
// D0 are built straight to VIR.
// PREBUILT: _ZN1DD0Ev
// PREBUILT: _ZThn16_N1DD0Ev
// PREBUILT: _ZThn16_N1D5otherEi
struct L {
    long l;
    virtual ~L();
    virtual int first();
};
struct R {
    long r;
    virtual ~R();
    virtual int other(int);
};
struct D : L, R {
    ~D() override;
    int other(int) override;
};

D::~D() {}

int D::other(int v)
{
    return v;
}
