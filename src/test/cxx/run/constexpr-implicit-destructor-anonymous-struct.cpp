// [dcl.constexpr]/6: a constexpr destructor of a class template's member whose
// subobject has an implicit destructor is constexpr when that one's
// subobjects' are, here through an anonymous struct (libc++'s
// _LIBCPP_COMPRESSED_PAIR): std::vector with test_allocator in a constant
// expression.
template <class T> struct Counted {
    int dead = 0;
    constexpr ~Counted() { dead = -1; }
};

template <class T> struct Layout {
    struct {
        T *pointer;
        [[no_unique_address]] Counted<T> counted;
    };
    constexpr Layout() : pointer() {}
};

template <class T> struct Holder {
    Layout<T> layout;
    constexpr Holder() {}
    constexpr ~Holder() {}
};

constexpr bool usable()
{
    Holder<int> holder;
    return holder.layout.pointer == nullptr;
}
static_assert(usable());

int main()
{
    return 0;
}
