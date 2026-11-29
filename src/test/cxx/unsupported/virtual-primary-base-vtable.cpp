struct A { virtual void f(); };
// the key function emits the virtual table without the record ever being
// laid out
/* cxx-unsupported: lowering */
struct D : virtual A {
    virtual void k();
    D() {}
};
void D::k() {}
