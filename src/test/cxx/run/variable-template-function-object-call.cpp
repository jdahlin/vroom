/* A variable template of a function object type called with a template-id
   (LLVM's CastTo<T>(x) in make_isa_range), also inside a function
   template where the argument is dependent. */
#include <stdio.h>

namespace detail {
template <typename U> struct cast_func {
    template <typename T> U operator()(T &&v) const
    {
        return static_cast<U>(v) + 1;
    }
};
} // namespace detail
template <typename To> inline constexpr detail::cast_func<To> cast_to{};

template <typename T, typename R> auto convert(R &&r)
{
    static_assert(sizeof(decltype(cast_to<T>(r))) == sizeof(T), "");
    return cast_to<T>(r);
}

int main()
{
    double d = 2.5;
    printf("%d %ld\n", cast_to<int>(d), convert<long>(d));
    return 0;
}
