/* cxx-run-flags: -std=c++17 */
/* [temp.deduct]/8: a function template whose return type names its own
   specialization (f(t) in decltype after ->): the inner use is a
   substitution failure, so the candidate drops out and the other is chosen
   (nlohmann::detail::from_json_fn through is_getable). */
template <class T> auto f(T t) -> decltype(f(t), void());
template <class T> auto f(T *t) -> void;
template <class T, class = decltype(f(*static_cast<T *>(nullptr)))>
constexpr int pick(int)
{
    return 1;
}
template <class T> constexpr int pick(long)
{
    return 2;
}
static_assert(pick<int>(0) == 2);
static_assert(pick<int *>(0) == 1);
int main()
{
    return pick<int>(0) == 2 && pick<int *>(0) == 1 ? 0 : 1;
}
