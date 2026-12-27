//% flags -std=c++20
/* [class.access.base]/5.4 with [impl.clang]: a name found in two bases by the
   same declaration keeps the binding of the first base that has it: a private
   binding first is an error whichever access the later base's has, a public
   one first is accepted (clang's order dependence, the three-base cases too) */
/* diag-differs: clang says "'a' is a private member of 'X'" */
struct B {
    enum { a = 1 };
};
struct X : B {
  private:
    using B::a;
};
struct Y : B {
  public:
    using B::a;
};
struct W : B {
  private:
    using B::a;
};
struct Z : Y, X {};
struct PrivateFirst : X, Y {};
struct PublicFirst : Y, X {};
struct ThroughBase : Z, W {};
struct ThroughBaseLast : W, Z {};
static_assert(PrivateFirst::a == 1);
static_assert(PublicFirst::a == 1);
static_assert(ThroughBase::a == 1);
static_assert(ThroughBaseLast::a == 1);
