/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.virtual], [dcl.fct.spec], [class.pre]/5: virtual, override and
   final where they cannot be, an override of a final function or of
   another return type, a base marked final */

struct A {
    virtual int f() const;
    virtual void g() final;
    virtual ~A();
    int h() override;
    void k() final;
    static virtual void s();
    virtual A(int);
    virtual int m;
};
virtual void free_function();
struct B : A {
    long f() const;
    void g();
    int x;
};
struct C : A {
    int f() const override;
    ~C() override;
};
struct Sealed final {};
struct FromSealed : Sealed {};
