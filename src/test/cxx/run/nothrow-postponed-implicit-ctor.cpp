// A class template specialization whose implicit or defaulted default
// constructor is postponed must be realized on demand when
// implicit_constructor_throws inspects its default member initializers (e.g.
// from noexcept(...) or __is_nothrow_constructible).

int may_throw() { return 7; }

template <class Derived, class U> struct bit_field_group {
    constexpr bit_field_group() = default;
    constexpr bit_field_group(U v) : value_(v) {}
    constexpr U value() const { return value_; }

  private:
    U value_ = 0;
};

struct bits1 : bit_field_group<bits1, unsigned char> {
    using bit_field_group::bit_field_group;
};

template <class T> struct throwing_holder {
    throwing_holder() = default;
    T x = may_throw();
};

static_assert(__is_nothrow_constructible(bits1));
static_assert(noexcept(bits1()));
static_assert(__is_nothrow_constructible(bit_field_group<bits1, unsigned char>));
static_assert(!__is_nothrow_constructible(throwing_holder<int>));
static_assert(!noexcept(throwing_holder<int>()));

int main()
{
    bits1 b{};
    if (b.value() != 0)
        return 1;
    bits1 b2(5);
    if (b2.value() != 5)
        return 2;
    throwing_holder<int> h{};
    if (h.x != 7)
        return 3;
    return 0;
}
