/* [class.default.ctor]/2: an implicit default constructor is deleted when a
   subobject's constructor is "inaccessible from the defaulted default
   constructor": from that class, not from where it is asked first.  The
   constructors here are private templates with default arguments. */
template <int> struct Outer;
template <int N> class Inner {
    friend struct Outer<N>;
    template <class T = int> Inner(T = 0) : value(4)
    {
    }

  public:
    Inner(const Inner &) = default;
    int value;
};
template <int N> struct Outer {
    Inner<N> inner;
};
template <int N> struct Derived : Inner<N> {
};
struct Stranger {
    Inner<1> inner;
};

/* (asked first outside the friend, then used) */
static_assert(__is_constructible(Outer<0>));
static_assert(!__is_constructible(Inner<0>));
/* (asked first where it is not accessible, the friend's after it) */
static_assert(!__is_constructible(Inner<1>));
static_assert(!__is_constructible(Stranger));
static_assert(!__is_constructible(Derived<1>));
static_assert(__is_constructible(Outer<1>));

/* (the friend's own answer is not everybody's) */
struct Friend;
class Private {
    friend struct Friend;
    template <class T = int> Private(T = 0)
    {
    }

  public:
    Private(const Private &) = default;
    int one = 1;
};
struct Friend {
    static int make()
    {
        Private made;
        return made.one;
    }
    static int make_new()
    {
        Private *made = new Private;
        int one = made->one;
        delete made;
        return one;
    }
};
struct Holder {
    Private p;
};
static_assert(!__is_constructible(Holder));
static_assert(!__is_constructible(Private));

/* (one of several: a protected one is usable from a derived class) */
class Several {
  protected:
    Several(int = 0) : value(5)
    {
    }
    template <class... T> Several(T...) : value(6)
    {
    }

  public:
    int value;
};
struct FromSeveral : Several {
};
static_assert(__is_constructible(FromSeveral));
static_assert(!__is_constructible(Several));

int main()
{
    Outer<0> zero;
    Outer<1> one;
    if (zero.inner.value + one.inner.value != 8)
        return 1;
    if (Friend::make() + Friend::make_new() != 2)
        return 2;
    return FromSeveral().value - 5;
}
