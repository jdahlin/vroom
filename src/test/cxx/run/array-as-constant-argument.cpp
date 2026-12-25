/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg.nontype]/2: an array is no int and is converted to a pointer; a template that takes an int is no
// candidate for it (an internal error).
template <int t> int chosen(int)
{
    return 0;
}
template <int *t> int chosen(int)
{
    return 1;
}
template <const int *t> int constant(int)
{
    return *t;
}
template <long t> int constant(int)
{
    return 0;
}
int numbers[2];
constexpr int constants[2] = {7, 8};
static_assert(numbers);

int main()
{
    return !(chosen<numbers>(0) == 1 && constant<constants>(0) == 7);
}
