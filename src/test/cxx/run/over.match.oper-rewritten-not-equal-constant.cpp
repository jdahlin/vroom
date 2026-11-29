/* [over.match.oper]/9, [expr.const]: x != y rewritten to !(x == y) is a
   constant expression where the call of operator== is one */
enum Tag : unsigned short { a, b, c };
template <class T> struct TagRange {
    constexpr TagRange(T f, T l) : first(f), last(l) {}
    constexpr TagRange(T t) : first(t), last(t) {}
    constexpr TagRange() : TagRange(static_cast<T>(0)) {}
    constexpr bool operator==(const TagRange o) const { return first == o.first && last == o.last; }
    T first; T last;
};
using R = TagRange<Tag>;
constexpr R kAll(a, c);
struct S {
    template <class T, R range> T get() const;
};
template <class T, R range> T S::get() const { static_assert(range != kAll); return range.first; }
static_assert(kAll != R(a));
constexpr bool differs = kAll != R(b);
static_assert(differs);
int main() { S s; return s.get<int, b>() != 1 || s.get<int, R(b, c)>() != 1; }
