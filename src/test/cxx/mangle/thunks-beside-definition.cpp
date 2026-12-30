/* [abi:mangling-special-thunks]: the unit that defines a function defines its
   thunks, with the vcall offset of a function of a virtual base, also when the
   virtual table is another unit's */
namespace Test13 {
  struct B1 {
    virtual B1 &foo1();
  };
  struct Pad1 {
    virtual ~Pad1();
  };
  struct Proxy1 : Pad1, B1 {
    virtual ~Proxy1();
  };
  struct D : virtual Proxy1 {
    virtual ~D();
    virtual D &foo1();
  };
  D& D::foo1() {
    return *this;
  }

}
// MANGLE: _ZTcvn8_n32_v8_n24_N6Test131D4foo1Ev
