// [temp.inst]/2, /5: a member with a deduced return type that is never used
// instantiates nothing, though what it would return could not be (V8's
// base::iterator_range<It>::rbegin over a forward iterator)
extern "C" int printf(const char *, ...);

namespace n {
template <class It> class RI {
    static_assert(sizeof(It) == 99, "bad");
public:
    It cur; constexpr explicit RI(It i) : cur(i) {}
};
template <class It> constexpr RI<It> make_ri(It i) { return RI<It>(i); }
}
template <class It> class range {
public:
    range(It b, It e) : b_(b), e_(e) {}
    auto rbegin() const { return n::make_ri(e_); }
    It begin() const { return b_; }
    It b_, e_;
};
template <class T> auto Reversed(T &t) { return t.rbegin(); }
class Outer {
public:
    struct it { int *p; };
    range<it> all() const { return range<it>(it{nullptr}, it{nullptr}); }
};

int main()
{
    Outer o;
    printf("%d\n", o.all().begin().p == nullptr);
}
