/* cxx-run-flags: -std=c++20 */
/* [class.dtor]/4: a prospective destructor whose constraints are not
   satisfied is not the class's destructor; the defaulted one is.  A holder of
   Storage<int> must not call the constrained, undefined one (libstdc++'s
   std::optional payload at C++20: a crash on destruction). */
template <class T>
union Storage {
    Storage() : empty() {}
    ~Storage() = default;
    ~Storage() requires (!__is_trivially_destructible(T)) {}
    char empty;
    T value;
};
struct Counted {
    ~Counted() {}
};
struct Holder {
    Storage<int> trivial;
    Storage<Counted> counted;
};
struct Derived : Holder {};

int main()
{
    {
        Derived d;
    }
    static_assert(__is_trivially_destructible(Storage<int>));
    static_assert(!__is_trivially_destructible(Storage<Counted>));
    return 0;
}
