// <valarray> [numarray]
#include <assert.h>
#include <cstddef>
#include <string>
#include <valarray>

using Ints = std::valarray<int>;
using Sizes = std::valarray<size_t>;

static bool is(const Ints &v, std::initializer_list<int> l)
{
    return v.size() == l.size() && (v == Ints(l)).min();
}

int main()
{
    const int from[] = {3, 1, 2};
    Ints a(from, 3), b = {10, 20, 30};
    assert(is(a + b, {13, 21, 32}) && is(b - 1, {9, 19, 29}) &&
           is(100 / b, {10, 5, 3}) && is(-a, {-3, -1, -2}) &&
           is(a << 1, {6, 2, 4}) && is(~a, {~3, ~1, ~2}));
    assert(a.sum() == 6 && a.min() == 1 && a.max() == 3);
    const std::valarray<bool> less = a < 3;
    assert(!less[0] && less[1] && less[2] && (!less)[0]);
    a *= 2;
    a += b;
    assert(is(a, {16, 22, 34}));
    a = 5;
    assert(is(a, {5, 5, 5}));
    a = Ints{1, 2, 3, 4};
    assert(is(a.shift(1), {2, 3, 4, 0}) && is(a.shift(-1), {0, 1, 2, 3}) &&
           is(a.cshift(1), {2, 3, 4, 1}) && is(a.cshift(-5), {4, 1, 2, 3}));
    assert(is(a.apply([](int x) { return x * x; }), {1, 4, 9, 16}));
    Ints c = static_cast<Ints &&>(a);
    assert(a.size() == 0 && c.size() == 4);
    swap(a, c);
    a.resize(2, 7);
    assert(is(a, {7, 7}) && Ints(3)[2] == 0 && is(Ints(4, 2), {4, 4}));

    Ints m(12);
    for (int i = 0; i != 12; ++i)
        m[static_cast<size_t>(i)] = i;
    const Ints &k = m;
    assert(is(k[std::slice(1, 3, 4)], {1, 5, 9}));
    const std::gslice g(1, Sizes{2, 3}, Sizes{6, 2});
    assert(is(k[g], {1, 3, 5, 7, 9, 11}));
    assert(is(k[k % 5 == 0], {0, 5, 10}) && is(k[Sizes{4, 2, 2}], {4, 2, 2}));
    m[std::slice(0, 3, 1)] = Ints{7, 8, 9};
    m[std::slice(0, 2, 1)] += Ints{1, 1};
    m[k > 9] = 0;
    m[Sizes{5, 6}] = m[std::slice(0, 2, 1)];
    m[std::gslice(7, Sizes{2}, Sizes{1})] *= Ints{2, 3};
    assert(is(m, {8, 9, 9, 3, 4, 8, 9, 14, 24, 9, 0, 0}));

    const std::valarray<double> d = {1, 4, 9};
    assert(sqrt(d)[2] == 3 && pow(d, 2.0)[1] == 16 && abs(-d)[0] == 1 &&
           atan2(d, d)[0] == std::atan(1.0));
    int n = 0;
    for (const int x : m)
        n += x;
    assert(n == m.sum());
    std::valarray<std::string> s = {"a", "b"};
    s += std::string("x");
    const std::valarray<std::string> t = s + s;
    assert(t[1] == "bxbx" && t.size() == 2);
}
