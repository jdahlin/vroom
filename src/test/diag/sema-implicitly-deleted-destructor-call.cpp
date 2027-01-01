/* diag-vxx-flags: -std=c++20  */
/* [class.dtor]/7, [dcl.fct.def.delete]/2: an explicit call of a destructor
   that is deleted only implicitly, for a subobject's */
struct Deleted {
    ~Deleted() = delete;
};
class Private {
    ~Private();
};
struct NonTrivial {
    ~NonTrivial();
};

struct Member {
    Deleted d;
};
struct Base : Private {
};
struct Array {
    Member m[2];
};
struct Defaulted {
    ~Defaulted() = default;
    Deleted d;
};
union Variant {
    NonTrivial n;
    int i;
};
struct Anonymous {
    union {
        NonTrivial n;
        int i;
    };
};
template <class T> struct Holds {
    T t;
};

void calls(Deleted &a, Member &b, Base &c, Array &d, Defaulted &e, Variant &f,
           Anonymous &g, Holds<Deleted> *h)
{
    a.~Deleted();
    b.~Member();
    c.~Base();
    d.~Array();
    e.~Defaulted();
    f.~Variant();
    g.~Anonymous();
    h->~Holds();
    h->Holds<Deleted>::~Holds();
}

/* [temp.deduct]/8: and no such call in the immediate context */
template <class T>
concept Destroyable = requires(T &t) { t.~T(); };
static_assert(!Destroyable<Deleted>);
static_assert(!Destroyable<Member>);
static_assert(!Destroyable<Base>);
static_assert(!Destroyable<Array>);
static_assert(!Destroyable<Defaulted>);
static_assert(!Destroyable<Variant>);
static_assert(!Destroyable<Anonymous>);
static_assert(!Destroyable<Holds<Deleted>>);

/* a provided destructor is not deleted */
union Provided {
    ~Provided() {}
    NonTrivial n;
    int i;
};
struct Plain {
    NonTrivial n;
};
static_assert(Destroyable<Provided>);
static_assert(Destroyable<Plain>);
static_assert(Destroyable<Holds<int>>);
void allowed(Provided &a, Plain &b, Holds<int> &c)
{
    a.~Provided();
    b.~Plain();
    c.~Holds();
}
