/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
constexpr int n = 0;
struct S { int n[3]; } constexpr s = {1, 2, 3};
extern int m;
template <const int &> struct R {};
R<*(&n + 1)> a;
R<s.n[3]> b;
R<*(s.n + 3)> c;
R<*(&m + 1)> d;
/* [temp.arg.nontype]/3 */
namespace std { struct type_info { type_info(const type_info &) = delete; }; }
template <decltype(auto)> struct Y {};
Y<&typeid(int)> pointer;
Y<typeid(int)> reference;
struct U { int : 32; };
constexpr U bits = __builtin_bit_cast(U, 0);
/* [temp.constr.atomic]: a constraint that asks for itself */
struct Movable {
    template <typename T> requires __is_constructible(Movable, T) explicit Movable(T) noexcept;
    Movable(Movable &&) noexcept = default;
};
static_assert(__is_constructible(Movable, Movable &&));
static_assert(!__is_constructible(Movable, int));
template <class T> concept Inf = requires(T &v) { { begin(v) }; };
void begin(Inf auto &v) {}
struct Range {} range;
void ranges() { begin(range); }
