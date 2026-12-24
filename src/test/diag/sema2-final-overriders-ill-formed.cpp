/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.virtual]/2: "in a derived class, if a virtual member function of a
   base class subobject has more than one final overrider, the program is
   ill-formed." */
struct A {
    virtual void f();
    virtual void g();
};
struct B : virtual A {
    void f() override;
};
struct C : virtual A {
    void f() override;
};
struct Two : B, C {};
/* (said once) */
struct Below : Two {};
struct Own : B, C {
    void f() override;
};
struct Dominated : B, virtual A {};
struct G : virtual A {
    void g() override;
};
struct Apart : B, G {};
/* two subobjects of one class */
struct B1 : B {};
struct B2 : B {};
struct Twice : B1, B2 {};
/* (without a virtual base each function is its own subobject's) */
struct N : A {
    void f() override;
};
struct M : A {
    void f() override;
};
struct Separate : N, M {};
/* the one that overrides both, before and after them */
struct Three : B, C, Own {};
/* overridden in a non-virtual base of the virtual one */
struct V : A {
    void f() override;
};
struct V1 : virtual V {
    void f() override;
};
struct V2 : virtual V {
    void f() override;
};
struct Deep : V1, V2 {};
template <class T, class U> struct Joined : T, U {};
Joined<B, C> joined;
Joined<B, G> fine;
template <class T> struct Never : B, C {};
/* an overrider that is refused is the only error */
struct Static : B, C {
    static void f();
};
struct Returns : B, C {
    int f();
};
struct Final : virtual A {
    void f() final;
};
struct OfFinal : B, Final {
    void f();
};
/* (these override nothing) */
struct Const : B, C {
    void f() const;
};
struct Overload : B, C {
    static void f(int);
};
