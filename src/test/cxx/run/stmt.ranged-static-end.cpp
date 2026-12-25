/* cxx-run-flags: -std=c++17 -fsema2 */
// [stmt.ranged]/1.2: begin-expr and end-expr are range.begin() and range.end(),
// of a static member too
struct Sentinel {
};
struct Counter {
    int left;
    int operator*() const { return left; }
    Counter &operator++()
    {
        left--;
        return *this;
    }
    bool operator!=(Sentinel) const { return left != 0; }
};
struct Range {
    int count;
    Counter begin() const { return {count}; }
    static constexpr Sentinel end() { return {}; }
};
struct Fixed {
    static const int values[3];
    static const int *begin() { return values; }
    static const int *end() { return values + 3; }
};
const int Fixed::values[3] = {1, 2, 3};
int main()
{
    int sum = 0;
    for (int i : Range{4})
        sum += i;
    for (int i : Fixed())
        sum += i;
    return sum != 16;
}
