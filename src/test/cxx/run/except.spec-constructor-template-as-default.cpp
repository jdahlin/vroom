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
