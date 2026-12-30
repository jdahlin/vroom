/* diag-vxx-flags: -std=c++20  -fsyntax-only */
/* [class.copy.assign]/2, [class.virtual]/2: an implicit assignment operator
   that overrides a base's virtual one is held to what every overrider is */
struct F;
struct Final {
    virtual F &operator=(const F &) final;
};
struct F : Final {};
struct G;
struct Gone {
    virtual G &operator=(const G &) = delete;
};
struct G : Gone {};
struct H;
struct Kept {
    virtual H &operator=(const H &);
};
struct H : Kept {
    const int c = 1;
};
struct K;
struct Other {
    virtual int operator=(const K &);
};
struct K : Other {};
struct I;
struct Pure {
    virtual I &operator=(I &&) = 0;
};
struct I : Pure {
    I();
    I(const I &);
};
I i;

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
