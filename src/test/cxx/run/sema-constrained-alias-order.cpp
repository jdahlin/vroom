/* [temp.constr.order], [impl.clang]: what the parameters of a constrained
   alias ask is no part of the atomic constraint that names the alias */
/* cxx-run-flags: -std=c++20 */
template <class T>
concept Sized = sizeof(T) > 0;
template <Sized T> using Pointer = T *;
template <class T>
constexpr int f(Pointer<T>)
    requires Sized<Pointer<T>>
{
    return 1;
}
template <class T>
constexpr int f(T *)
    requires Sized<T *> && true
{
    return 2;
}
static_assert(f((int *)0) == 2);
template <class T>
constexpr int g(T)
    requires Sized<Pointer<T>>
{
    return 1;
}
template <class T>
constexpr int g(T)
    requires Sized<T *> && true
{
    return 2;
}
static_assert(g(1) == 2);
int main() { return 0; }
