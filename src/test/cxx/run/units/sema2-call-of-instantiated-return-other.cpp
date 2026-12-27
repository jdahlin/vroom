/* sema2-call-of-instantiated-return.cpp's definitions */
template <class A, class B> struct Pair {
    A first;
    B second;
    Pair() = default;
    Pair(const Pair &) = default;
    Pair(Pair &&) = default;
    Pair &operator=(const Pair &) = default;
};
struct Made {
    Pair<char[4], long long> text() const;
    Pair<int, long long> numbers() const;
};

Pair<char[4], long long> Made::text() const
{
    Pair<char[4], long long> p;
    p.first[0] = 'a';
    p.second = 1;
    return p;
}
Pair<int, long long> Made::numbers() const
{
    Pair<int, long long> p;
    p.first = 0;
    p.second = 2;
    return p;
}
