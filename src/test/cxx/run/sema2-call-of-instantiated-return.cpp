/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-call-of-instantiated-return-other.cpp */
/* [abi:calls] a call of a function defined in another unit, whose return
   type the call itself instantiates, a specialization with its own copy
   members */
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

long long through(const Made &m)
{
    auto [buf, len] = m.text();
    return buf[0] + len + m.numbers().second;
}

int main()
{
    Made m;
    return through(m) != 'a' + 3;
}
