// what programs count on where a vector's iterator is a class of std: unqualified calls of std's functions, and ++ of what
// their own begin() returns.  Our iterators are pointers
#include <algorithm>
#include <assert.h>
#include <string>
#include <utility>
#include <vector>

struct Node {
    std::vector<Node *> children;
    using iterator = std::vector<Node *>::iterator;
    iterator begin() { return children.begin(); }
    iterator end() { return children.end(); }
};

// (found when it is instantiated)
template <class N> static auto place(N *node)
{
    return make_pair(node, node->begin());
}

namespace own
{
// one of the program's own is found first
template <class It> static int count(It, It, int) { return -1; }
static int counted(std::vector<int> &v) { return count(v.begin(), v.end(), 1); }
} // namespace own

// what is asked is whether the call is well-formed, which the standard says it is not
template <class T, class = void> constexpr bool sorts = false;
template <class T> constexpr bool sorts<T, decltype(sort(T(), T()))> = true;
static_assert(!sorts<int *>);

int main()
{
    std::vector<int> v = {3, 1, 2};
    sort(v.begin(), v.end());
    assert(v[0] == 1 && v[2] == 3);
    assert(find(v.begin(), v.end(), 2) == v.begin() + 1);
    fill(v.begin(), v.end(), 7);
    assert(v[1] == 7 && own::counted(v) == -1);

    Node a, b, top{{&a, &b}};
    assert(*++top.begin() == &b && *--top.end() == &b);
    assert(place(&top).first == &top && *place(&top).second == &a);
}
