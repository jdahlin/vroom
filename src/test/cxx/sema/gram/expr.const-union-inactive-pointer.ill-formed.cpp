// [expr.const]/5.8, [class.union]/2: a pointer or reference to a union member
// that is no longer the active one reads nothing
#pragma clang diagnostic ignored "-Winvalid-constexpr"
union U {
    int a;
    double b;
};
union V {
    int a;
    int c;
};
struct S {
    int x, y;
};
union W {
    S s;
    int b;
    int arr[2];
};

constexpr int other_type()
{
    U u{1};
    int *p = &u.a;
    u.b = 2.5;
    return *p;
}
constexpr int same_type()
{
    V u{1};
    int *p = &u.a;
    u.c = 2;
    return *p;
}
constexpr int reference()
{
    V u{1};
    int &r = u.a;
    u.c = 2;
    return r;
}
constexpr int subobject()
{
    W u{{1, 2}};
    int *p = &u.s.y;
    u.b = 3;
    return *p;
}
constexpr int element()
{
    W u{.arr = {1, 2}};
    int *p = &u.arr[1];
    u.b = 3;
    return *p;
}
constexpr int copy_assigned()
{
    V u{1};
    int *p = &u.a;
    V v{.c = 7};
    u = v;
    return *p;
}
constexpr int stored_through()
{
    V u{1};
    int *p = &u.a;
    u.c = 2;
    *p = 4;
    return *p;
}
static_assert(other_type() || true); /*% error */
static_assert(same_type() || true); /*% error */
static_assert(reference() || true); /*% error */
static_assert(subobject() || true); /*% error */
static_assert(element() || true); /*% error */
static_assert(copy_assigned() || true); /*% error */
static_assert(stored_through() || true); /*% error */

// the member active again, and copies of a union, stay constant
constexpr int active_again()
{
    V u{1};
    int *p = &u.a;
    u.c = 2;
    u.a = 5;
    return *p;
}
constexpr int copied()
{
    V u{1};
    u.c = 2;
    V v = u;
    u.a = 3;
    v = u;
    return v.a;
}
static_assert(active_again() == 5);
static_assert(copied() == 3);
