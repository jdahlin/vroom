/* diag-vxx-flags: -std=c++20 -fsyntax-only -fsema2 */
/* one error each: what follows a declaration that did not parse is analysed, no refusal and no error at line 1 */
extern "C" {
struct Y {
    struct I {};
};
struct Y::I;
int after = undeclared;
}
template <typename T> concept Broken = requires { { a ... }; };
Broken<int> f();
enum Values { first = 1; second, third };
static_assert(third == 3);
template <typename T> void g(int x = T::error) {}
void h() { g<int>(); }
int y = h(
