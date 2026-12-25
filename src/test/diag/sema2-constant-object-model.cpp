/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.const]/5: casts between classes, members before their lifetime,
   pointers past what they may reach, references of unknown binding */
struct Base { int b; };
struct Base2 { int c; };
struct Derived : Base, Base2 {};
struct Bottom : Derived {};
constexpr Derived derived{};
constexpr const Base *b1 = &derived;
constexpr const Bottom *no_bottom = (const Bottom *)b1;
constexpr const Derived *is_derived = (const Derived *)b1;
struct V { int v; };
struct L : virtual V {};
struct R : virtual V {};
struct D : L, R {};
D d;
constexpr L *l = &d;
constexpr V *v = l;
static_assert(v == (V *)(R *)&d);
struct Early {
    struct Inner { constexpr int f() const { return 0; } };
    int a = b.f();
    Inner b;
};
constexpr Early early;
struct Late { struct Inner { constexpr int f() const { return 0; } }; Inner b; int a = b.f(); };
constexpr Late late;
int n;
constexpr int *far = &n + 1 + (unsigned long)-1;
int none[5][0];
constexpr int zero() { return &none[3] - &none[0]; }
extern int unbounded1[], unbounded2[];
static_assert(unbounded1 != unbounded2);
struct Flexible { int n; int more[]; };
extern Flexible flexible;
constexpr int *more = flexible.more;
template <int N> struct Array { static constexpr int size() { return N; } static constexpr int n = N; };
void sizes(const Array<3> &a, Array<3> b)
{
    constexpr int one = a.size(), two = a.n;
    constexpr int three = b.size(), four = b.n;
}
extern const int A;
const int B = A;
const int A = 5;
constexpr int C = B;
struct Bound { const int &r; };
constexpr Bound bound{1};
static_assert(bound.r == 1);
void automatic() { constexpr Bound here{1}; constexpr static Bound kept{1}; }
constexpr int f() { return 1; }
int folded[(int)((int (*)())f)()];
int not_folded[(int)((double (*)())f)()];
union U { int n; struct Q { constexpr int f() const { return 1; } } q; };
constexpr U u = {0};
constexpr int inactive = u.q.f();
