/* [temp.dep.type], [class.protected]/1: a class template with a dependent
   base may derive from a class whose protected members it names: each
   specialization's to check, in the class's own declarations as in its
   functions' bodies, a local class's of a function template included
   (tst_qabstractslider.cpp's Tracker : Slider). */
class Base {
  protected:
    enum Change { None, Some = 3 };
    struct Nested {
        int held = 4;
    };
    static int count;
    virtual int changed(Change)
    {
        return 1;
    }

  public:
    virtual ~Base() = default;
    int call()
    {
        return changed(Some);
    }
};
int Base::count = 5;
struct Middle : Base {
};

template <class T> int local()
{
    struct Tracker : T {
        using Base::Change;
        Base::Change last = Base::None;
        Base::Nested nested;
        int size = sizeof(Base::Nested);
        enum { Size = sizeof(Base::Nested) };
        int changed(Base::Change change) override
        {
            last = change;
            return 2;
        }
    };
    Tracker tracker;
    int called = tracker.call();
    return called * 100 + int(tracker.last) * 10 + tracker.nested.held;
}

template <class T> struct Outer : T {
    using Kept = Base::Nested;
    Kept kept;
    struct Inner {
        Base::Nested nested;
        int read(Base::Change change)
        {
            return nested.held + int(change);
        }
    };
    int outside(Base::Change change);
    static int copied;
    int run()
    {
        return Inner().read(Base::Some) + outside(Base::Some) + kept.held;
    }
};
template <class T> int Outer<T>::outside(Base::Change change)
{
    return int(change);
}
template <class T> int Outer<T>::copied = Base::count;

int main()
{
    if (local<Middle>() != 234)
        return 1;
    if (Outer<Middle>().run() != 14)
        return 2;
    return Outer<Middle>::copied == 5 ? 0 : 3;
}
