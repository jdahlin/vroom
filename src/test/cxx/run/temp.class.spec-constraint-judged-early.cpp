// [temp.class.spec]: a partial specialization whose constraint is judged
// against an instantiation made before it, which instantiates another class
// template's partial specialization, is itself found afterwards.
/* cxx-run-flags: -std=c++20 */
template <class T> struct Box { T v; Box(T v) : v(v) {} };
template <class T, class U> struct Pick { static constexpr int n = 0; };
template <class T> struct Pick<T, char> { static constexpr int n = 1; };
template <class T> concept Boxed = Pick<T, char>::n == 1 && requires(const T t) { t.v; };
template <class T, class C = char, class E = void> struct Format { static constexpr int n = 0; };
static_assert(Format<int>::n == 0);
template <class T, class C> requires __is_enum(T) struct Format<T, C> { static constexpr int n = 1; };
template <Boxed T, class C> struct Format<T, C> { static constexpr int n = 2; };
enum E {};
static_assert(Format<E>::n == 1 && Format<Box<int>>::n == 2 && Format<long>::n == 0);
int main(){}
