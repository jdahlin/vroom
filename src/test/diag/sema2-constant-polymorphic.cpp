/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.virtual]/8, [expr.delete]/3, [expr.new], [expr.typeid],
   [class.copy.ctor]/14 in constant expressions */
namespace std { using size_t = decltype(sizeof 0); enum class align_val_t : size_t {}; struct type_info {}; }
void *operator new(std::size_t, std::align_val_t);
struct A { int a; };
struct B : A { int b; };
struct C : A { int c; };
struct D : B, C {};
struct F1 { virtual const A *f() const; };
template <class T> struct F2 : F1 { virtual const T *f() const; };
template <class T> struct F3 : F2<T> { D d; constexpr F3(D d) : d(d) {} constexpr const D *f() const { return &this->d; } };
constexpr F3<B> fb(D{{{1}, 2}, {{3}, 4}});
constexpr F3<C> fc(D{{{1}, 2}, {{3}, 4}});
constexpr const F1 *pb = &fb, *pc = &fc;
static_assert(pb->f()->a == 1);
static_assert(pc->f()->a == 3);
struct P { virtual constexpr ~P() {} };
struct Q : P { void operator delete(void *); constexpr ~Q() {} };
constexpr bool global() { P *p = new Q; ::delete p; return true; }
constexpr bool own() { P *p = new Q; delete p; return true; }
static_assert(global());
static_assert(own());
struct alignas(64) O {};
constexpr bool aligned() { delete new O; return true; }
constexpr bool given() { delete new (std::align_val_t{64}) O; return true; }
static_assert(aligned());
static_assert(given());
extern Q q;
static_assert(&typeid(q) == &typeid(Q));
struct U { int x, y; };
constexpr U part() { U u; u.x = 1; return u; }
constexpr U copied() { U u; u.x = 1; U v = u; return v; }
static_assert(copied().x == 1);
struct X { char *p; constexpr ~X() {} };
struct Y : X { int y; virtual constexpr ~Y() {} };
struct Z : Y { int z; constexpr ~Z() override {} };
union VU { constexpr VU() : z() {} constexpr ~VU() {} Z z; };
constexpr int tail() { VU u; u.z.z = 4; ((Y &)u.z).Y::~Y(); int kept = u.z.z; u.z.z = 3; return kept * 10 + u.z.z; }
static_assert(tail() == 43);
