// [class.dtor]/8: a virtual destructor is not trivial, defaulted, implicit or
// deleted: __has_trivial_destructor, by which libstdc++'s std::optional
// selects the destructor of its storage.
/* cxx-run-flags: -std=c++20 -w */
inline void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }
struct NonTrivial {
    ~NonTrivial();
};
struct Virtual {
    virtual ~Virtual() = default;
};
struct Derived : Virtual {
};
struct Member {
    Virtual v;
};
struct Deleted {
    ~Deleted() = delete;
};
struct DeletedOver {
    ~DeletedOver() = delete;
    NonTrivial n;
};
struct VirtualDeleted {
    virtual ~VirtualDeleted() = delete;
};
struct DefaultedDeleted {
    ~DefaultedDeleted() = default;
    Deleted d;
};
struct Private {
    Private();

  private:
    ~Private() = default;
};
static_assert(!__has_trivial_destructor(Virtual));
static_assert(!__has_trivial_destructor(Derived));
static_assert(!__has_trivial_destructor(Member));
static_assert(!__has_trivial_destructor(DeletedOver));
static_assert(!__has_trivial_destructor(VirtualDeleted));
static_assert(__has_trivial_destructor(Deleted));
static_assert(__has_trivial_destructor(DefaultedDeleted));
static_assert(__has_trivial_destructor(Private));

int destroyed;
struct Counts {
    ~Counts() { destroyed++; }
};
struct Resolver : Virtual {
    Counts c;
};
template <class T> union Storage {
    char empty;
    T value;
    constexpr Storage() : empty() {}
    ~Storage() = default;
    constexpr ~Storage()
        requires(!__has_trivial_destructor(T))
    {
    }
};
struct Holder : Virtual {
    Storage<Resolver> town;
    Storage<Derived> other;
    Holder() {}
};

int main()
{
    {
        Holder h;
        new (static_cast<void *>(&h.town.value)) Resolver;
        h.town.value.~Resolver();
    }
    return destroyed - 1;
}
