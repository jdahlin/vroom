// an allocator with a reallocate(), which a vector of bytes asks for more room, and one of other objects does not
// since 20
#include <assert.h>
#include <stdlib.h>
#include <string>
#include <vector>

static int made, grown;

template <class T> struct Extending {
    using value_type = T;
    Extending() = default;
    template <class U> Extending(const Extending<U> &)
    {
    }
    T *allocate(size_t n)
    {
        ++made;
        return static_cast<T *>(malloc(n * sizeof(T)));
    }
    void deallocate(T *p, size_t)
    {
        free(p);
    }
    T *reallocate(T *p, size_t old, size_t n)
    {
        ++grown;
        // (always elsewhere, so that a use of the old place is seen)
        T *const to = static_cast<T *>(malloc(n * sizeof(T)));
        if (p) {
            __builtin_memcpy(static_cast<void *>(to), p,
                             (old < n ? old : n) * sizeof(T));
            __builtin_memset(static_cast<void *>(p), 0xa5, old * sizeof(T));
            free(p);
        }
        return to;
    }
    bool operator==(const Extending &) const = default;
};

int main()
{
    std::vector<int, Extending<int>> v;
    for (int i = 0; i < 100; ++i) {
        v.push_back(i ? v.front() + i : 1000); // (1000 + i)
    }
    for (int i = 1; i < 100; ++i)
        assert(v[static_cast<size_t>(i)] == 1000 + i);
    assert(grown && !made);

    v.shrink_to_fit();
    v.push_back(v[5]); // (an object that moves)
    assert(v.back() == 1005);
    v.shrink_to_fit();
    v.insert(v.begin(), v[7]);
    assert(v.front() == 1007 && v[1] == 1000 && v.size() == 102);
    v.shrink_to_fit();
    v.resize(300, v[2]);
    assert(v[299] == 1001 && v[101] == 1005);
    v.erase(v.begin() + 1, v.begin() + 101);
    assert(v.size() == 200 && v[0] == 1007 && v[1] == 1005);

    made = grown = 0;
    std::vector<std::string, Extending<std::string>> s;
    for (int i = 0; i < 50; ++i)
        s.push_back("a string that is not short " + std::to_string(i));
    assert(made && !grown && s[49].ends_with("49") && s[0].ends_with(" 0"));
}
