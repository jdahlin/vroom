/* float_control(except, on, push) saves the environment before the change:
   the pop after it restores the one without the pragma, and the operations
   after it are constant again */
#pragma float_control(except, on, push)
constexpr float inside = 3.14f;
#pragma float_control(pop)

template <typename T> constexpr bool is_infinite(T v)
{
    return v && v / 2 == v;
}
constexpr float huge = 1e38f * 3.4029f;
static_assert(is_infinite(huge), "");
static_assert(!is_infinite(inside), "");

int main()
{
    return !is_infinite(huge) || is_infinite(inside);
}
