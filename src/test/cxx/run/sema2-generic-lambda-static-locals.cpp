/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.inst], [expr.prim.lambda.capture]/7: a generic lambda of a function
// template names, without capturing them, the static locals and constants
// of its own instantiation of the body around it
template <class T> int sizes()
{
    static constexpr int width = sizeof(T);
    static int calls = 0;
    constexpr int twice = 2 * sizeof(T);
    auto add = [&](auto x) {
        auto inner = [&](auto y) { return y + width; };
        return inner(x) + twice + ++calls;
    };
    return add(0);
}

int main()
{
    if (sizes<char>() != 1 + 2 + 1)
        return 1;
    if (sizes<int>() != 4 + 8 + 1)
        return 2;
    return sizes<int>() == 4 + 8 + 2 && sizes<char>() == 1 + 2 + 2 ? 0 : 3;
}
