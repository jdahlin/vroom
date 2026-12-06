// [expr.eq]/3, [expr.rel]/4: null pointers compare equal; two different
// members of one object are distinct objects.
struct S {
    int a, b;
} s;
constexpr void *null = 0;
constexpr void *pv = static_cast<void *>(&s.a);
constexpr void *qv = static_cast<void *>(&s.b);

static_assert(null < static_cast<int *>(nullptr) == false);
static_assert(null <= static_cast<int *>(nullptr));
static_assert(null >= static_cast<int *>(nullptr));
static_assert(null == pv == false);
static_assert(qv != pv);
static_assert(!(qv == pv));

int main()
{
    return 0;
}
