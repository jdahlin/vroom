/* cxx-run-flags: -std=c++20 */
/* [basic.scope.class]: the trailing-return-type of a member of a member class
   of a class template specialization names the member class's own members
   (boost cobalt's race_variadic_impl::awaitable::all_void) */
template <bool, class A, class B> struct cond { using type = A; };
template <class A, class B> struct cond<false, A, B> { using type = B; };
struct tag {};
template <class... Args> struct impl {
    struct awaitable {
        using Index = int;
        constexpr static bool all_void = ((sizeof(Args) == 1) && ...);
        Index index = 3;
        auto position() -> Index { return index; }
        auto await_resume(const tag &) -> typename cond<all_void, int, long>::type
        {
            if constexpr (all_void)
                return index;
            else
                return 0;
        }
    };
};
int main()
{
    impl<char, char>::awaitable a;
    impl<int, char>::awaitable b;
    return a.await_resume(tag{}) == 3 && b.await_resume(tag{}) == 0 && a.position() == 3 ? 0 : 1;
}
