// [basic.scope.pdecl]: the header's inline function names `internal` from
// inside compiler::cpp, where a later namespace of that name must not hide
// the outer one (protobuf's internal::cpp and compiler::internal)
namespace outer {
namespace internal {
namespace cpp {
template <class F>
auto Visit(const long *d, F f) -> decltype(f(d))
{
    if (auto r = f(d))
        return r;
    return {};
}
} // namespace cpp
} // namespace internal
namespace compiler {
namespace cpp {
inline bool Has(const long *l, int k)
{
    return internal::cpp::Visit(l, [&](const long *x) { return *x == k; });
}
} // namespace cpp
} // namespace compiler
} // namespace outer
