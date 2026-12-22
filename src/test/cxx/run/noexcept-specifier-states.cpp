/* [except.spec]/13, [class.mem]/6, [temp.inst]/15: an exception
   specification analysed when the class is complete, kept in a template and
   instantiated where it is needed; of destructors, nested classes and
   members of class templates */
int throwing(int);
int quiet(int) noexcept;
long quiet(long);

template <class T> struct Holder {
    T value;
    void call() noexcept(noexcept(quiet(value))) { quiet(value); }
    void again() noexcept(noexcept(this->call())) { call(); }
    template <class U> U both(U u) noexcept(noexcept(quiet(value)) &&
                                            sizeof(u) == later)
    {
        return u;
    }
    /* (never needed: its specification is invalid with int) */
    void unused() noexcept(T::none);
    static constexpr unsigned long later = 4;
};

template <class T> struct Resource {
    ~Resource() noexcept(sizeof(T) == 1) {}
};
struct Owner {
    Resource<int> r;
};
struct Quiet {
    Resource<char> r;
};

struct Outer {
    struct In {
        void f(int a) noexcept(noexcept(quiet(a)));
        static void g() noexcept(sizeof(In) == 4) {}
        int member;
    };
};

template <class U> U templated(U b) noexcept(noexcept(quiet(b)))
{
    return b;
}

void Outer::In::f(int b) noexcept(noexcept(quiet(b))) {}

int quiet(int a) noexcept { return a; }
long quiet(long a) { return a; }

int main()
{
    Holder<int> a{1};
    Holder<long> b{1};
    static_assert(noexcept(a.call()) && !noexcept(b.call()));
    static_assert(noexcept(a.again()) && !noexcept(b.again()));
    static_assert(noexcept(a.both(1)) && !noexcept(a.both('a')) &&
                  !noexcept(b.both(1)));
    static_assert(__is_nothrow_destructible(Quiet) &&
                  !__is_nothrow_destructible(Owner));
    static_assert(noexcept(Outer::In().f(1)));
    static_assert(noexcept(templated(1)) && !noexcept(templated(1L)));
    a.again();
    b.again();
    Outer::In().f(1);
    Outer::In::g();
    return a.both(1) + b.both(2) + static_cast<int>(templated(3L)) - 6;
}
