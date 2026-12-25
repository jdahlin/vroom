/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.start.static]: a long double variable of static storage duration
   initialized by a constant has its value's bytes, as an array element's
   (the variable's own were zeros) */
constexpr long double constant = 3.5L;
long double scalar = 3.5L;
long double array[1] = {3.5L};
struct Holder {
    static constexpr long double member = 3.5L;
};
const long double *taken = &constant;
const long double *held = &Holder::member;

static bool same(const long double &a, const long double &b)
{
    return __builtin_memcmp(&a, &b, sizeof a) == 0;
}

int main()
{
    static const long double zero[1] = {};
    if (same(array[0], zero[0]))
        return 1;
    if (!same(scalar, array[0]))
        return 2;
    if (!same(*taken, array[0]) || !same(*held, array[0]))
        return 3;
    return 0;
}
