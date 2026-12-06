// The address of a weak function or variable is a constant expression;
// comparing it with another address or null is not (clang: "comparison
// against address of weak declaration ... can only be performed at
// runtime"), so the comparisons below are evaluated when the program runs.
[[gnu::weak]] int weak_function() { return 3; }
[[gnu::weak]] int weak_variable = 4;
[[gnu::weak]] int missing_function();

constexpr int (*function_pointer)() = &weak_function;
constexpr int *variable_pointer = &weak_variable;
constexpr bool same = &weak_function == &weak_function;
static_assert(same, "the same declaration's address");

int main()
{
    if (function_pointer() != 3 || *variable_pointer != 4)
        return 1;
    bool present = &missing_function != nullptr;
    if (present)
        return 2;
    if (!&weak_function)
        return 3;
    return 0;
}
