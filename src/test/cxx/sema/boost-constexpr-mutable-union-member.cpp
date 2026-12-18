// Boost boost/system/detail/generic_category.hpp:79: a constexpr
// constructor value-initializing a mutable member of an anonymous union
// in a polymorphic base class (boost::system::detail::error_category).
// EXPECT: pass
struct error_category {
    unsigned long long id_;
    union {
        mutable unsigned char stdcat_[32];
        void const *stdcat_align_;
    };
    constexpr explicit error_category(unsigned long long id) noexcept
        : id_(id), stdcat_()
    {
    }
    virtual const char *name() const noexcept = 0;
};

struct generic_error_category : error_category {
    constexpr generic_error_category() noexcept : error_category(123) {}
    const char *name() const noexcept override { return "generic"; }
};

template <class T>
struct holder {
    static constexpr generic_error_category instance{};
};

const error_category *p = &holder<void>::instance;

int main()
{
    return p->id_ == 123 ? 0 : 1;
}
