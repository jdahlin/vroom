/* cxx-run-flags: -std=c++11 */
// [dcl.constexpr]/1, [class.static.data]/3: before C++17 a constexpr
// definition of a static data member outside its class is a definition as
// any other (not an inline variable), usable in constant expressions.
struct S {
    static const int k;
    static const int *address();
};
constexpr int S::k = 7;
const int *S::address() { return &k; }
static_assert(S::k == 7, "");
template <typename T> union U {
    static const int k1;
    T t;
};
template <typename T> constexpr int U<T>::k1 = sizeof(U<T>);
static_assert(U<char>::k1 == 1, "");

int main(int argc, char **)
{
    return *S::address() + U<int>::k1 - 11 + argc - 1;
}
