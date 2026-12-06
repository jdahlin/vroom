// [expr.eq]: the addresses of different members of an element of a
// constexpr array of class objects, and of the same member of two
// elements, are different objects' (the offsets of each from the array).
struct P {
    int x, y;
};
constexpr P a[2] = {{1, 2}, {3, 4}};
static_assert(&a[0].x != &a[0].y);
static_assert(&a[0].x != &a[1].x);
static_assert(&a[1].y == &a[1].y);
static_assert(&a[0].y != &a[1].x);

int main()
{
    if (&a[0].x == &a[0].y || &a[0].x == &a[1].x || &a[1].y != &a[1].y)
        return 1;
    return 0;
}
