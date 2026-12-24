/* diag-vxx-flags: -std=c++20 */
int g;
auto simple = [g] { return g; };
auto defaulted = [=] { return 1; };
template <class T> concept C = requires(T t) { [g] {}; };
