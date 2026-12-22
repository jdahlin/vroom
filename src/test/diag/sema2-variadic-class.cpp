/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.variadic]: template-ids of a variadic class template on clang's
   lines, and an expansion of a pattern that waits */
template<class H, class... T> struct Head {};
template<class... T> struct Pointers { Head<int, T*...> r; };
Head<> none;
