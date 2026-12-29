/* diag-vxx-flags: -std=c++26 */
/* what C++23 and C++26 took in is no extension in them, and `{x}` for a scalar
   says nothing in an instantiation */
struct S { static int operator()(int i) { return i; } };
int call = S()(1) + []() static { return 2; }();

template <typename... Ts> int last(Ts... ts) { return ts...[sizeof...(ts) - 1]; }
int three = last(1, 2, 3);

template <typename... Ts> struct Friends { friend Ts...; };
Friends<S> friends;

struct Pair { int a, b; };
template <typename T> int sum(T t) { auto [...all] = t; return (all + ...); }
int five = sum(Pair{2, 3});

template <typename T> Pair braced(T t) { return {.a{t}, .b{t}}; }
Pair one = braced(1);
Pair two = {.a{1}, .b = 2};
