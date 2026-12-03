/* cxx-run-flags: -std=c++17 */
// [expr.prim.lambda.closure]/1: a generic lambda's body, instantiated while
// a decltype or sizeof operand needs its return type, may contain a lambda.
template <class T> T &&declval();
template <class F, class T>
constexpr bool invocable = sizeof(decltype(declval<F>()(declval<T>()))) > 0;

int main()
{
    int x = 5;
    auto outer = [](auto &p) {
        auto inner = [](const auto *a, const auto *b) { return *a == *b; };
        return inner(&p, &p);
    };
    static_assert(invocable<decltype(outer), int &>, "");
    if (outer(x))
        return 0;
    return 1;
}
