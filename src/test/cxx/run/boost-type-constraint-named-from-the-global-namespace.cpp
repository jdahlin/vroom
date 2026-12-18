/* [impl.clang]: a function template with a type-constraint written ::ns::concept<sig> is code-generated (boost asio async_wait). */
/* cxx-run-flags: -std=c++20 */
namespace outer { namespace inner {
template <class T, class... S> concept token_for = true;
} }
template <::outer::inner::token_for<void(int)> T = int>
int f(T t = int()) { return 0; }
int main() { return f(); }
