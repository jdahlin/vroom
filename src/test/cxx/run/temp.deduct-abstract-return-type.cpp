// [impl.clang] in a substitution, a function type whose return type is an
// abstract class type is a deduction failure (C++17's [temp.deduct]/11.11):
// libc++'s T&& __declval(int) / T __declval(long) pair for an abstract T.

template <class T> T &&declval_(int);
template <class T> T declval_(long);
template <class T> decltype(declval_<T>(0)) declval() noexcept;

struct Shape {
    virtual int sides() const = 0;
};
struct Square : Shape {
    int sides() const override { return 4; }
};

template <class T> constexpr bool is_rvalue_ref = false;
template <class T> constexpr bool is_rvalue_ref<T &&> = true;

static_assert(is_rvalue_ref<decltype(declval<Shape>())>);

int count(const Shape &s) { return s.sides(); }

int main()
{
    Square q;
    if (count(q) != 4)
        return 1;
    return 0;
}
