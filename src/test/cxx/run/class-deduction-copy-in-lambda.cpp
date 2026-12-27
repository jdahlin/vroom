/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/1.4: the copy deduction candidate, for an lvalue of
// the template's own specialization in a lambda of an instantiation.
template <class T> struct Box {
    T value;
    Box(T v) : value(v) {}
};
template <class T> int unbox(T v)
{
    Box label{v};
    auto copy = [&] { return Box{label}; };
    static_assert(__is_same(decltype(copy()), Box<T>));
    return copy().value;
}

int main() { return unbox(4) != 4; }
