// a defaulted friend comparison of a class template's specialization, first
// reached by a range-for in a template's static member initializer
template <class T> struct Iter {
    const T *p;
    constexpr Iter &operator++() { ++p; return *this; }
    constexpr const T &operator*() const { return *p; }
    friend constexpr bool operator==(const Iter &, const Iter &) = default;
};
struct Range {
    int values[3] = {1, 2, 4};
    constexpr Iter<int> begin() const { return {values}; }
    constexpr Iter<int> end() const { return {values + 3}; }
};
inline constexpr Range range;
template <int N> struct Sum {
    static constexpr int total()
    {
        int k = 0;
        for (int v : range)
            k += v;
        return k;
    }
    static constexpr int value = total();
};
static_assert(Sum<1>::value == 7);
int main() { return Sum<1>::value != 7; }
