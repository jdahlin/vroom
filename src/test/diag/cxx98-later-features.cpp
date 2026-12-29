/* diag-vxx-flags: -std=c++03 -Wall */
/* [impl.clang]: what clang takes of later editions before C++11, and how it
   reads what they changed */
template <class T> struct V {};
/* [temp.names]/3 is C++11's */
V<V<int>> two;
V<V<V<int>>> three;
template <int N> struct I { enum { n = N }; };
int shifted[I<8 >> 2>::n == 2 ? 1 : -1];
/* [class.virtual]/5 */
struct Base { virtual void f(); virtual void g(); virtual ~Base(); };
struct Derived final : Base { void f() override; void g() final; ~Derived(); };
/* __nullptr is a keyword in every edition */
int *null = __nullptr;
/* a template's name is no type: `auto less` declares it anew */
template <class T> struct less { bool operator()(T, T); };
int named() { auto less = 1; return less; }
struct K {};
int refused() { auto K = 1; return K; }
/* [dcl.init.aggr]/1: a list initializes an aggregate alone */
struct Atomic { Atomic(); Atomic(bool); int x; };
Atomic atomic = {false};
Atomic omitted[2] = {};
/* a move member deletes no copy member */
struct Movable { Movable(); Movable(Movable &&) = default; Movable &operator=(Movable &&) = default; };
int copied(const Movable &a) { Movable b(a); return sizeof b; }
/* a constructor that is not trivial runs: there is no constexpr */
struct Mutex { long x[4] = {0}; Mutex() = default; ~Mutex() = default; };
struct Plain { int x; };
void unused() { Mutex m; Plain p; }
