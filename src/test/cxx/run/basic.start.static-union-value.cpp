/* [basic.start.static]/2, [class.union]/2: a constant union is data, its
   active member's value (std::optional's; V8's instance-type-inl.h). */
/* cxx-run-symbols-differ: clang drops an unused constant */
union U { char n; int i; long l; constexpr U() : n() {} constexpr U(int v) : i(v) {} };
struct Opt { U u; bool has; constexpr Opt() : u(), has(false) {} constexpr Opt(int v) : u(v), has(true) {} };
constexpr Opt make(int v) { if (v) return Opt(v); return Opt(); }
consteval Opt now(int v) { return make(v); }
constexpr Opt a = make(3);
constexpr Opt b = make(0);
constexpr Opt arr[2] = {make(0), make(7)};
Opt c = Opt(4);
union V { int i; float f; constexpr V(float x) : f(x) {} };
constexpr V d = V(2.0f);
const Opt *p[] = {&a, &b, arr, &c};
constexpr Opt pick() { return now(5); }
int g() { constexpr Opt o = pick(); return o.u.i; }
int main() {
    const volatile Opt *q = p[0];
    return !(q->has && q->u.i == 3 && !p[1]->has && p[2][1].u.i == 7 && c.u.i == 4 && d.f == 2.0f && g() == 5 && pick().u.i == 5);
}
