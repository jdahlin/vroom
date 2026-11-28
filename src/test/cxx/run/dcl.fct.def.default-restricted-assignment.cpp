/* [dcl.fct.def.default]/2: an assignment operator explicitly defaulted
   protected or private has that access even when it is trivial, and
   [class.copy.assign]/7 deletes the operator of a class that cannot reach
   a subobject's; /9: it stays trivial */
extern "C" int printf(const char *, ...);

struct Counted {
    int n = 0;
    Counted &operator=(const Counted &)
    {
        n++;
        return *this;
    }
};

/* V8's IndirectHandleBase */
class Handle {
protected:
    Handle() = default;
    Handle &operator=(const Handle &) = default;

public:
    long *slot = nullptr;
};
struct Local : Handle {
};

static_assert(!__is_assignable(Handle &, const Handle &));
static_assert(!__is_assignable(Handle &, Handle &&));
static_assert(__is_trivially_assignable(Local &, const Local &));
static_assert(__is_trivially_copyable(Handle));
static_assert(__is_trivially_copyable(Local));
static_assert(__is_standard_layout(Handle));

class Hidden {
    Hidden &operator=(const Hidden &) = default;
};
struct Inherits : Hidden {
};
struct Further : Inherits {
};
struct Holds {
    Hidden h;
};
static_assert(!__is_assignable(Inherits &, const Inherits &));
static_assert(!__is_assignable(Inherits &, Inherits &&));
static_assert(!__is_assignable(Further &, const Further &));
static_assert(!__is_assignable(Holds &, const Holds &));
static_assert(__is_trivially_copyable(Holds));

class Befriending {
    friend struct Friend;
    Befriending &operator=(const Befriending &) = default;
};
struct Friend {
    Befriending b;
};
static_assert(__is_assignable(Friend &, const Friend &));

struct Both {
protected:
    Both &operator=(const Both &) = default;
    Both &operator=(Both &&) = default;
};
struct FromBoth : Both {
};
static_assert(!__is_assignable(Both &, Both &&));
static_assert(__is_trivially_assignable(FromBoth &, FromBoth &&));
static_assert(__is_trivially_assignable(FromBoth &, const FromBoth &));

struct CopyHidden {
    CopyHidden &operator=(CopyHidden &&) = default;

private:
    CopyHidden &operator=(const CopyHidden &) = default;
};
static_assert(__is_assignable(CopyHidden &, CopyHidden &&));
static_assert(!__is_assignable(CopyHidden &, const CopyHidden &));

/* not trivial: the operator is called */
class Base {
public:
    Base() = default;
    Base(int v) : x(v) {}
    int get() const { return x; }
    int count() const { return c.n; }

protected:
    Base &operator=(const Base &) = default;
    Counted c;
    int x = 0;
};
struct Derived : Base {
    using Base::Base;
};

/* the left operand may be a base class subobject: its tail padding is
   another member's */
class Tail {
    friend struct Padded;
    Tail &operator=(const Tail &) = default;
    int i = 0;
    char c = 0;

public:
    Tail() = default;
    Tail(int a, char b) : i(a), c(b) {}
    int sum() const { return i + c; }
};
struct Padded : Tail {
    char d = 9;
    Padded() = default;
    Padded(int a, char b) : Tail(a, b) {}
    void base_assign(const Tail &t)
    {
        Tail &me = *this;
        me = t;
    }
};

template <class T> struct Held {
    T v{};

protected:
    Held &operator=(const Held &) = default;
};
template <class T> struct Holder : Held<T> {
};
static_assert(!__is_assignable(Held<int> &, const Held<int> &));

/* [dcl.fct.def.default]/5: defaulted after its first declaration */
struct Outside {
    Counted c;
    Outside &operator=(const Outside &);
};
Outside &Outside::operator=(const Outside &) = default;

int main()
{
    long v = 5;
    Local l, m;
    m.slot = &v;
    l = m;
    Derived a(3), b(4);
    a = b;
    Padded p(1, 2);
    Tail t(10, 20);
    p.base_assign(t);
    Holder<int> h, i;
    i.v = 7;
    h = i;
    Outside o, q;
    o = q;
    printf("%ld %d %d %d %d %d %d\n", *l.slot, a.get(), a.count(), p.sum(), p.d,
           h.v, o.c.n);
}
