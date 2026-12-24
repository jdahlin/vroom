// A class whose default constructor is the specialization of a constructor
// template ([class.default.ctor]/1): what its noexcept-specifier says of the
// arguments chosen decides an implicit constructor's exception specification
// ([except.spec]/7).  sema2 read the template's own, dependent one: an
// internal error, also for a new-expression that calls another constructor
// (libc++'s tuple and unique_ptr).
void *operator new(decltype(sizeof 0), void *place) noexcept { return place; }

template <bool B> struct P {
    int value = 1;
    template <class T = int> P() noexcept(B && sizeof(T) == 4) {}
    P(int v) : value(v) {}
};
struct D : P<true> {};
struct E : P<false> {};
struct M { P<true> p; };
struct N { P<false> p; };
static_assert(noexcept(P<true>()) && !noexcept(P<false>()));
static_assert(noexcept(D()) && !noexcept(E()));
static_assert(noexcept(M()) && !noexcept(N()));
static_assert(noexcept(D{}) && !noexcept(E{}));
static_assert(__is_nothrow_constructible(D) && !__is_nothrow_constructible(E));

// the first use of each class is in the unevaluated operand
struct First {
    template <class T = int> First(T = 0) noexcept(sizeof(T) == 4);
};
struct Derived : First {};
static_assert(noexcept(Derived()));
struct Virtual : virtual First {};
static_assert(noexcept(Virtual()));
struct Other : First {};
struct Member {
    Other o[2];
    Member() = default;
};
static_assert(noexcept(Member()));
template <class T> struct Holder {
    T value;
    Holder() = default;
};
struct Third : First {};
static_assert(__is_nothrow_constructible(Holder<Third>));

int main()
{
    alignas(P<false>) char place[sizeof(P<false>)];
    P<false> *made = new (place) P<false>(7);
    if (made->value != 7)
        return 1;
    P<false> *heap = new P<false>;
    int value = heap->value;
    delete heap;
    return value - 1;
}
