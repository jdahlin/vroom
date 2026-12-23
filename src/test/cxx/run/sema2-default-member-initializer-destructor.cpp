/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: os!=windows */
/* [class.base.init]/12, [class.dtor]/15: a default member initializer
   makes a member whose destructor is potentially invoked where the class's
   constructors and destructor are, not where the initializer is written; and
   a class template's constructor destroys no object of its class */

template <class T> struct Delete {
    constexpr void operator()(T *p) const
    {
        static_assert(sizeof(T) > 0);
        delete p;
    }
};

template <class T> struct Pointer {
    T *p = nullptr;
    constexpr Pointer() noexcept {}
    constexpr ~Pointer()
    {
        if (p)
            Delete<T>()(p);
    }
};

struct Incomplete;
/* (as std::unique_ptr: the destructor is not constexpr) */
template <class T> struct Owned {
    T *p = nullptr;
    Owned() {}
    ~Owned()
    {
        static_assert(sizeof(T) > 0);
    }
};
/* (its constructor and destructor are another unit's) */
struct Elsewhere {
    Elsewhere();
    ~Elsewhere();
    Pointer<Incomplete> one{};
    Pointer<Incomplete> two = {};
    /* [dcl.init.general]: the T() is the member, no temporary */
    Owned<Incomplete> three = Owned<Incomplete>();
    Owned<Incomplete> four = Owned<Incomplete>{};
};

int size()
{
    return sizeof(Elsewhere);
}

int destroyed;

template <class T> struct Counted {
    T value{};
    Counted() {}
    ~Counted()
    {
        destroyed++;
    }
};

struct Holder {
    Counted<int> member{};
    Holder() {}
};
struct Aggregate {
    Counted<long> member{};
};
struct Derived : Counted<short> {};

Counted<char> make()
{
    return Counted<char>();
}

void take(Counted<unsigned>) {}

int main()
{
    {
        Holder holder;
        Aggregate aggregate;
        Derived derived;
        Counted<int *> array[2];
        make();
        take(Counted<unsigned>());
        delete new Counted<float>;
        delete[] new Counted<double>[2];
    }
    if (destroyed != 10)
        return 1;
    return size() == 0;
}
