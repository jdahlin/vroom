/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* cxx-run-units: sema2-destructors-where-defined-2.cpp */
/* [class.base.init]/12, [class.dtor]/13: a subobject's destructor is needed
   where a constructor or destructor of its class is defined, not where an
   object is made by ones only declared */
template <int N> inline int gone = 0;
template <int N> struct Count {
    ~Count() { gone<N>++; }
};

/* constructor and destructor in the other unit */
struct Elsewhere {
    Count<2> member;
    Elsewhere();
    ~Elsewhere();
};
/* the constructor here, which destroys the member when it throws, the
   destructor in the other unit */
struct Split {
    Count<7> member;
    Split(bool fail);
    ~Split();
};

/* never completed: nothing may instantiate Pair<Never>'s destructor */
template <class T> struct Pair {
    T *begin;
    T *end;
    constexpr Pair() : begin(nullptr), end(nullptr) {}
    constexpr ~Pair() { gone<0> += static_cast<int>(end - begin); }
};
struct Opaque {
    struct Never;
    Pair<Never> pair;
    Opaque();
    ~Opaque();
};
struct HoldsOpaque {
    Opaque opaque;
    HoldsOpaque() {}
};

/* defined later here; its users come first */
struct Later {
    Count<1> member;
    Later();
    ~Later();
};
struct UsesLater {
    Later later;
    UsesLater() {}
};
struct UsesElsewhere {
    Elsewhere elsewhere;
    UsesElsewhere() {}
};
/* defaulted after the class */
struct Defaulted {
    Count<3> member;
    Defaulted();
    ~Defaulted();
};
struct Implicit {
    Defaulted defaulted;
};
struct Base {
    Count<4> member;
    Base();
    ~Base();
};
struct Derived : Base {
    Derived() {}
};
struct Element {
    Count<5> member;
    Element();
    ~Element();
};
struct Array {
    Element elements[3];
    Count<6> members[2];
    Array() {}
};
/* an implicit copy constructor beside declared ones */
struct Copied {
    Count<8> member;
    Copied();
    ~Copied();
};

int main()
{
    {
        UsesLater later;
        UsesElsewhere elsewhere;
        Implicit implicit;
        Derived derived;
        Array array;
        Copied first;
        Copied second = first;
    }
    bool caught = false;
    try {
        Split split(true);
    } catch (int) {
        caught = true;
    }
    {
        Split split(false);
    }
    __builtin_printf("%d %d %d %d %d\n", gone<0>, gone<1>, gone<2>, gone<3>,
                     gone<4>);
    __builtin_printf("%d %d %d %d %d\n", gone<5>, gone<6>, gone<7>, gone<8>,
                     caught);
}

Later::Later() {}
Later::~Later() {}
Defaulted::Defaulted() {}
Defaulted::~Defaulted() = default;
Base::Base() {}
Base::~Base() {}
Element::Element() {}
Element::~Element() {}
Copied::Copied() {}
Copied::~Copied() {}
Split::Split(bool fail)
{
    if (fail)
        throw 1;
}
