/* [class.dtor]/7, [temp.friend]/1: a base's private destructor is accessible
   to a class whose template the base befriends, as std::pair's is */
//% flags -std=c++17
template <class A, class B> struct Pair;
template <class A, class B> class Base {
    template <class, class> friend struct Pair;
    Base() = default;
    ~Base() = default;
    Base(const Base &) = default;
    Base &operator=(const Base &) = delete;
};
template <class A, class B> struct Pair : private Base<A, B> {
    A first;
    B second;
    Pair(A a, B b) : first(a), second(b) {}
    Pair(const Pair &) = default;
};
/* and to a class nested in a friend */
class Hidden {
    friend class Outer;
    ~Hidden() {}
};
class Outer {
  public:
    struct Inner {
        Hidden member;
        int value = 4;
    };
};
int main()
{
    Pair<int, long> p(1, 2);
    Pair<int, long> q = p;
    Outer::Inner inner;
    return q.first + static_cast<int>(q.second) + inner.value - 7;
}
