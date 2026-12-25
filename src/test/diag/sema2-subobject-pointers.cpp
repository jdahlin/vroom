/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.add]/5, [expr.rel]/4: pointers to subobjects of one object that are
   of no one array, or whose order is unspecified */
struct Empty {}; struct Empty2 {};
struct M : Empty { int a, b; }; M m;
static_assert(&m.a < &m.b);
struct N { [[no_unique_address]] Empty e; int a; int b[2]; [[no_unique_address]] Empty2 f; }; N n;
static_assert(&n.a < &n.b[1]); static_assert(&n.a < n.b + 2);
static_assert((void*)&n.a < (void*)(n.b+1));
struct D1 : M { int c; }; D1 d;
constexpr bool x = &d.a < &d.c;
static_assert(&d.a < &d.b);
static_assert((void*)&d < (void*)&d.c);
static_assert((void*)&n < (void*)&n.b);
int arr[2][3];
static_assert(&arr[0][1] < &arr[1][0]);
static_assert(&arr[0][3] <= &arr[1][0]);
constexpr long l1 = &arr[0][3] - &arr[1][0];
constexpr long l2 = &arr[0][3] - &arr[0][0];
union U { int a; struct { int p, q; } s; int z[4]; } u;
static_assert(&u.a < &u.s.q);
static_assert(&u.s.q < &u.z[3]);
constexpr long l3 = &m.b - &m.a;
constexpr long l4 = (char*)nullptr - (char*)nullptr;
constexpr long l5 = &m.b + 1 - &m.b;
constexpr auto cmp = &arr[0] == &arr[1];
struct Mixed {
    int a;
    constexpr bool ordered() const { return &a < &b; }

  private:
    int b;
};
static_assert(Mixed().ordered());
struct Left {
    int l;
};
struct Right {
    int r;
};
struct Both : Left, Right {
    int own;
} both;
constexpr bool bases = &both.l < &both.r;
constexpr bool base_and_member = &both.r < &both.own;
constexpr Both *beyond = (Both *)((Left *)&both + 1);
int grid[2][3];
constexpr int *past = &grid[2][0];
char huge[2200000000];
constexpr long far = &huge[2147483648] - &huge[0];
static_assert(far == 2147483648 && &huge[2147483648] > &huge[1]);
