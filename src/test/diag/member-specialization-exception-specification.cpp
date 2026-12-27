/* [except.spec]/4, /8: the exception specification of an explicit
   specialization of a member, and of a destructor without one */
template <class T> struct A {
    int f() const noexcept(sizeof(T) == 1);
    int g() const;
};
template <> int A<char>::f() const { return 0; }
template <> int A<int>::f() const noexcept { return 0; }
template <> int A<int>::g() const noexcept { return 0; }

struct Throwing {
    ~Throwing() noexcept(false);
};
struct Holds {
    Throwing part;
    ~Holds();
};
Throwing::~Throwing() {}
Holds::~Holds() noexcept {}
