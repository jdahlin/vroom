/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* a static_assert that failed changes nothing of what its function computes:
   the function is defined, and its calls are no second error */
template <class T> constexpr int in_template() { static_assert(sizeof(T) == 1); return 1; }
static_assert(in_template<int>() == 1);
constexpr int value = in_template<long>();
template <class T> constexpr bool ill_formed() { static_assert(missing(T, T) == 1); return true; }
static_assert(ill_formed<int>());
constexpr int plain() { static_assert(1 == 2, "never"); return 2; }
static_assert(plain() == 2);

/* (another statement's error leaves it without a definition) */
constexpr int other() { int *p = 1.0; return 1; }
static_assert(other() == 1);
