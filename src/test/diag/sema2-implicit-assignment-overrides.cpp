/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.copy.assign]/2: an implicit assignment operator overrides a base's
   virtual one of its signature: refused until its virtual table has it (it
   was left out, and a call through the base found the base's) */
struct S;
struct A {
    virtual A &operator=(const S &);
};
struct B : virtual A {
    B &operator=(const S &) override;
};
struct R : virtual A {
    R &operator=(const S &) override;
};
struct S : B, R {};

struct Below;
struct Above {
    virtual Above &operator=(Below &&);
};
struct Between : Above {};
struct Below : Between {};

/* (its own, or no copy of it: nothing implicit overrides) */
struct Own;
struct Other;
struct Base {
    virtual Base &operator=(const Own &);
    virtual Base &operator=(const Other &);
    virtual Base &operator=(const Base &);
    virtual Base &operator=(int);
};
struct Own : Base {
    Own &operator=(const Own &) override;
};
struct Other {};
struct Plain : Base {};
