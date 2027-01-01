// ++ of what begin() and its like return: our iterators are pointers, and programs count on those of other libraries
#include <array>
#include <assert.h>
#include <string>
#include <vector>

template <class It> static bool is_last(It i, It end)
{
    return ++i == end;
}

int main()
{
    std::vector<int> v = {1, 2, 3};
    const std::string s = "abc";
    std::array<int, 2> a = {4, 5};
    assert(*++v.begin() == 2 && *--v.end() == 3);
    assert(*++s.begin() == 'b' && *--s.cend() == 'c');
    assert(*--a.end() == 5);
    v.insert(++v.begin(), 7);
    assert(v[1] == 7 && v.size() == 4);
    v.erase(--v.end());
    assert(v.size() == 3 && is_last(--v.end(), v.end()));
}
