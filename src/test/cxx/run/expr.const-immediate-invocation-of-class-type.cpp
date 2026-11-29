/* [expr.const]/13: an immediate invocation of class type is its value
   (V8's consteval UniqueMapOfInstanceTypeCheck, returning std::optional). */
/* cxx-run-symbols-differ: clang folds what vcc does not */
template <class T> struct Opt {
    T v{}; bool has = false;
    constexpr Opt() = default;
    constexpr Opt(T x) : v(x), has(true) {}
};
template <class T> consteval Opt<int> check() { return {}; }
template <> consteval Opt<int> check<int>() { return {5}; }
constexpr Opt<int> pick(int t) { if (t == 1) return check<int>(); return check<char>(); }
static_assert(pick(1).v == 5);
static_assert(!pick(0).has);
Opt<int> run(int t) { return pick(t); }
int member() { return check<int>().v; }
int local() { Opt<int> o = check<int>(); o.v++; return o.v; }
int byref(const Opt<int> &o) { return o.v; }
int main() { constexpr auto a = pick(1); Opt<int> b = run(0);
    return !(a.has && !b.has && member() == 5 && local() == 6 && byref(check<int>()) == 5); }
