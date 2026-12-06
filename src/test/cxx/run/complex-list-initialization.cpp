// (clang's extension) _Complex T initialized by {real, imaginary}; an
// omitted part is zero, one complex clause is the whole value
constexpr _Complex double a = {1, 2};
constexpr _Complex double b = {3};
static_assert(__real a == 1 && __imag a == 2, "");
static_assert(__real b == 3 && __imag b == 0, "");

int run(double x, double y)
{
    _Complex double c = {x, y};
    _Complex double d{c};
    _Complex float e = {};
    return __real d == x && __imag d == y && __real e == 0 && __imag e == 0;
}

int main(int argc, char **)
{
    return run(argc, 2 * argc) && __imag a == 2 ? 0 : 1;
}
