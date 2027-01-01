// std::rotate and std::sample [alg.rotate], [alg.random.sample]: each length and middle, for each kind of iterator
#include <algorithm>
#include <assert.h>
#include <forward_list>
#include <iterator>
#include <list>
#include <vector>

template <class Container> static void rotates()
{
    for (int n = 0; n != 9; ++n)
        for (int m = 0; m <= n; ++m) {
            std::vector<int> v;
            for (int i = 0; i != n; ++i)
                v.push_back(i);
            Container c(v.begin(), v.end());
            const auto at = std::rotate(c.begin(), std::next(c.begin(), m), c.end());
            assert(std::distance(c.begin(), at) == n - m);
            int i = m;
            for (const int x : c) {
                assert(x == (n ? i % n : 0));
                ++i;
            }
        }
}

// gives one bit at a time
struct Coin {
    using result_type = unsigned;
    unsigned state = 1;
    static constexpr unsigned min()
    {
        return 0;
    }
    static constexpr unsigned max()
    {
        return 1;
    }
    unsigned operator()()
    {
        state = state * 1103515245 + 12345;
        return state >> 16 & 1;
    }
};

int main()
{
    rotates<std::vector<int>>();
    rotates<std::list<int>>();
    rotates<std::forward_list<int>>();

    // (one of ten, from a generator of bits: each comes about as often)
    const std::list<int> ten = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    int seen[10] = {};
    Coin coin;
    for (int i = 0; i != 2000; ++i) {
        std::vector<int> one;
        std::sample(ten.begin(), ten.end(), std::back_inserter(one), 1, coin);
        assert(one.size() == 1);
        ++seen[one[0]];
    }
    for (const int s : seen)
        assert(s > 120 && s < 280);
}
