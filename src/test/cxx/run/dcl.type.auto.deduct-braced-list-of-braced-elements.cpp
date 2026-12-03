/* [dcl.type.auto.deduct]/4, [temp.deduct.call]/1: a braced-init-list
   element of an initializer_list deduction is a non-deduced context: the
   other elements give the element type, and the braced ones initialize
   it, for auto and for a range-based for's range (LLVM's
   CallPromotionUtilsTest: for (auto &[N, O] : {std::pair{"a", 16},
   {"b", 64}})) */
/* declared here, not <utility>: the asan job has no C++ library headers */
namespace std
{
template <class E> class initializer_list {
    const E *first;
    unsigned long count;
    initializer_list(const E *f, unsigned long n)
        : first(f)
        , count(n)
    {
    }

public:
    initializer_list()
        : first(0)
        , count(0)
    {
    }
    unsigned long size() const { return count; }
    const E *begin() const { return first; }
    const E *end() const { return first + count; }
};
template <class A, class B> struct pair {
    A first;
    B second;
    pair(A a, B b)
        : first(a)
        , second(b)
    {
    }
};
template <class A, class B> pair(A, B) -> pair<A, B>;
} // namespace std
int main()
{
    auto l = { std::pair { "a", 16 }, { "bb", 20 } };
    if (l.size() != 2)
        return 1;
    int sum = 0;
    for (auto &[name, value] : { std::pair { "a", 16 }, { "bb", 16 }, { "ccc", 64 } })
        sum += value;
    if (sum != 96)
        return 2;
    return 0;
}
