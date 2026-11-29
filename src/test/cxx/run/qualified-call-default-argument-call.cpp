// [expr.call]/1, [over.call.func]: a call of an overloaded function named by
// a qualified-id whose qualifier's template-id needs a default template
// argument that is itself a call ([temp.arg.general]/8): the inner call must
// leave the outer name the callee.  abseil's CompressedTuple::get<I> calls
// StorageT<I>::get() so; vcc refused it, and in a member of a class template
// left that member undefined, a weak symbol that is address 0.
template <class T> constexpr bool use_base()
{
    return __is_empty(T);
}
template <class T, int I, bool B = use_base<T>()> struct Element {
    constexpr const T &get() const &
    {
        return value;
    }
    constexpr T &get() &
    {
        return value;
    }
    T value = 6;
};
struct Tuple : private Element<long, 1> {
    template <int I> constexpr const long &get() const &
    {
        return Element<long, I>::get();
    }
};
template <class A> struct Storage {
    const long &size_and_allocated() const
    {
        return metadata.template get<1>();
    }
    bool allocated() const
    {
        return size_and_allocated() & 1;
    }
    Tuple metadata;
};
extern "C" int printf(const char *, ...);
int main()
{
    Storage<char> storage;
    printf("%ld %d\n", storage.size_and_allocated(), storage.allocated());
    return storage.size_and_allocated() != 6;
}
