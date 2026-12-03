/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/1.1: the implicit guide of a primary template's
// constructor names a member type (value_type); for arguments that select an
// explicit specialization (std::vector<bool>) the guide's parameter types
// are still the primary's.
namespace std {
template <class T> class initializer_list {
    const T *first;
    decltype(sizeof 0) count;

public:
    initializer_list() : first(nullptr), count(0) {}
    const T *begin() const { return first; }
    decltype(sizeof 0) size() const { return count; }
};
} // namespace std

template <class T> struct Vec {
    using value_type = T;
    unsigned long n = 0;
    Vec(std::initializer_list<value_type> il) : n(il.size()) {}
    unsigned long size() const { return n; }
};
template <> struct Vec<bool> {
    using value_type = bool;
    unsigned long n = 0;
    Vec(std::initializer_list<value_type> il) : n(il.size()) {}
    unsigned long size() const { return n; }
};

int main()
{
    Vec v{true, false};
    Vec w{1, 2, 3};
    return v.size() == 2 && w.size() == 3 ? 0 : 1;
}
