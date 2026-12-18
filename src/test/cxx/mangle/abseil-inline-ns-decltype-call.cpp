// Abseil absl/profiling/hashtable.cc & profile_builder.cc: mangling a
// decltype return type whose qualified-id traverses an inline namespace.
namespace absl {
inline namespace lts_test {
namespace container_internal {
template <typename F, typename... Args>
int DecomposePair(F &&, Args &&...)
{
    return 0;
}
} // namespace container_internal
} // namespace lts_test
} // namespace absl

struct Policy {
    template <typename F, typename... Args>
    static decltype(absl::container_internal::DecomposePair(
        static_cast<F && (*)(void)>(nullptr)(),
        static_cast<Args && (*)(void)>(nullptr)()...))
    apply(F &&f, Args &&...args)
    {
        return absl::container_internal::DecomposePair(f, args...);
    }
};

int use()
{
    return Policy::apply(1, 2);
}
