// [temp.variadic]/5: a pack expansion in a braced-init-list that is a
// function argument (abseil's ShouldAnyUseBase), in overload resolution.
extern "C" int printf(const char *, ...);
namespace std
{ // as libc++'s: the compiler fills in the pointer and the length
template <class E> class initializer_list
{
    const E *begin_;
    decltype(sizeof 0) size_;

  public:
    constexpr initializer_list() noexcept : begin_(nullptr), size_(0) {}
    constexpr const E *begin() const noexcept { return begin_; }
    constexpr const E *end() const noexcept { return begin_ + size_; }
    constexpr decltype(sizeof 0) size() const noexcept { return size_; }
};
} // namespace std

template <bool B> struct constant {
    static constexpr bool value = B;
    constexpr operator bool() const { return B; }
};
using no = constant<false>;
using yes = constant<true>;
no any(std::initializer_list<no>);
yes any(std::initializer_list<bool>);

template <class T> constexpr bool small() { return sizeof(T) < 4; }
template <class... T> constexpr bool any_small()
{
    return decltype(any({constant<small<T>()>()...})){};
}

int sum(std::initializer_list<int> l)
{
    int s = 0;
    for (int v : l)
        s = s * 10 + v;
    return s;
}
template <int... N> int digits() { return sum({N...}); }
template <int... N> int one() { return sum({0, (N + 1)...}); }
struct S {
    int a;
};
int take(S s) { return s.a; }
template <class... T> int single(T... t) { return take({t...}); }
// [dcl.init.list]/5: the backing array lives in the returning frame, so the
// call is no sibling call
int literal() { return sum({8, 9}); }

int main()
{
    printf("%d %d\n", any_small<char, long>(), any_small<int, long>());
    printf("%d %d\n", digits<1, 2, 3>(), one<4, 5>());
    printf("%d %d\n", single(7), literal());
}
