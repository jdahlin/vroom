// The bases of a specialization not yet complete count for the copy-list
// check of class template argument deduction.
namespace std {
template <class E>
class initializer_list {
    const E *first;
    decltype(sizeof 0) count;
};
}

template <class T>
struct Box {
    Box(int);
    Box(std::initializer_list<T>);
};
template <class T>
Box(const Box<T> &) -> Box<T>;
template <class T>
struct D : Box<int> {};

void test(D<int> &d)
{
    Box b{d};
    static_assert(__is_same(decltype(b), Box<int>));
}
