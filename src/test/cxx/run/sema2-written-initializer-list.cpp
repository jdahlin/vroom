/* cxx-run-flags: -std=c++20 */
/* a constexpr std::initializer_list written T{...} is constant: its array
   lives as long as it does ([dcl.init.list]/6) */
namespace std {
template <class E> class initializer_list {
    const E *first;
    decltype(sizeof 0) count;

  public:
    constexpr initializer_list() noexcept : first(nullptr), count(0) {}
    constexpr const E *begin() const noexcept { return first; }
    constexpr const E *end() const noexcept { return first + count; }
    constexpr decltype(sizeof 0) size() const noexcept { return count; }
};
} // namespace std
extern "C" int printf(const char *, ...);

using List = std::initializer_list<int>;
struct Holder {
    List list;
};
struct Member {
    static constexpr List list = List{4, 5};
};
constexpr auto deduced = std::initializer_list<int>{1, 2, 3};
constinit List constant = List{6, 7};
constexpr List lists[2] = {List{8}, List{9, 10}};
template <class T> constexpr T variable = T{11, 12};
constexpr Holder holder = {List{13, 14}};
constexpr List empty = List{};
static_assert(variable<List>.begin()[1] == 12);

template <class T> int sum()
{
    static constexpr T list = T{15, 16};
    int total = 0;
    for (int i : list)
        total += i;
    return total;
}

int main()
{
    printf("%d %d %d\n", deduced.begin()[2], Member::list.begin()[1],
           constant.begin()[1]);
    printf("%d %d %d %d %d\n", lists[1].begin()[1], *variable<List>.begin(),
           holder.list.begin()[1], sum<List>(),
           static_cast<int>(empty.size()));
}
