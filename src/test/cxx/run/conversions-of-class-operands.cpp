/* [expr.cond]/4, [over.call.object]/2 and [temp.deduct.call]/4: conversions of
   class operands, as libc++'s concat_view, drop_while_view and minmax ask */
template <class T> T &&declared();

/* an xvalue, and a class whose conversion function returns a prvalue */
struct ToInt {
    int value;
    operator int() noexcept { return value; }
};
struct ToXvalue {
    int value;
    operator int &&() noexcept { return static_cast<int &&>(value); }
};
template <class X, class Y>
using Common = decltype(false ? declared<X>() : declared<Y>());
static_assert(__is_same(Common<int &&, ToInt &&>, int));
static_assert(__is_same(Common<ToInt &&, int &&>, int));
static_assert(__is_same(Common<int &&, ToXvalue &&>, int &&));
static_assert(__is_same(Common<int &, ToInt &>, int));

/* [expr.static.cast]/4: a function or an array to a reference to a pointer */
int seven() { return 7; }
int array[2] = {8, 9};
using Pointer = int (*)();
const Pointer &to_const = static_cast<const Pointer &>(seven);
Pointer &&to_rvalue = static_cast<Pointer &&>(seven);
int *const &to_element = static_cast<int *const &>(array);

/* a const object of a mutable lambda is called through its conversion to a
   pointer to function */
int called_const()
{
    const auto less = [](int i) mutable { return i < 3 ? 1 : 0; };
    return less(1) + less(5);
}

/* a pointer passed for a class: nothing completes what it points to */
struct Incomplete;
template <class T> struct Holder {
    T t;
};
template <class A, class B> struct Pair {};
template <class A, class B> int taken(const Pair<A, B> &) { return 1; }
int taken(...) { return 0; }
template <class T> int first_of(Holder<Incomplete> *const &, T) { return 1; }

int main()
{
    int three = 3;
    ToInt four{4};
    bool first = four.value == 3;
    int chosen = first ? static_cast<int &&>(three) : static_cast<ToInt &&>(four);
    Holder<Incomplete> *none = nullptr;
    if (chosen != 4)
        return 1;
    if (called_const() != 1)
        return 2;
    if (::taken(none) != 0 || ::taken(Pair<int, long>()) != 1)
        return 3;
    if (::first_of(none, 1) != 1)
        return 4;
    if (to_const() != 7 || to_rvalue() != 7 || *to_element != 8)
        return 5;
    return 0;
}
