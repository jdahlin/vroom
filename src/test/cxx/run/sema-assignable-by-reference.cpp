/* [meta.unary.prop], [temp.inst]/2: whether a class template's specialization
   that only a reference has named is assignable: it is instantiated for the
   answer.  Boost.Histogram's axes */
template <class T> struct Plain {
    T value;
};
template <class T> struct Throwing {
    Throwing &operator=(const Throwing &) noexcept(false) { return *this; }
};
template <class T> struct Fixed {
    Fixed &operator=(const Fixed &) = delete;
};
template <class T> struct Outer {
    struct Inner {};
};

static_assert(__is_assignable(Plain<int> &, const Plain<int> &));
static_assert(__is_nothrow_assignable(Plain<char> &, Plain<char> &&));
static_assert(__is_trivially_assignable(Plain<long> &, const Plain<long> &));
static_assert(__is_assignable(Throwing<int> &, Throwing<int> &&));
static_assert(!__is_nothrow_assignable(Throwing<char> &, Throwing<char> &&));
static_assert(!__is_assignable(Fixed<int> &, const Fixed<int> &));
static_assert(__is_assignable(Outer<int>::Inner &, Outer<int>::Inner));

int main() { return !__is_assignable(Plain<short> &, Plain<short>); }
