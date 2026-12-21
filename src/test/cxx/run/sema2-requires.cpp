/* cxx-run-flags: -fsema2 */
/* [expr.prim.req]: requires-expressions in concepts, static_assert and
   class template constraints */
template <class T, class U> concept same_as = __is_same(T, U);
template <class T> concept has_type = requires { typename T::type; };
template <class T> concept addable = requires(T x, T y) { x + y; };
template <class T> concept less = requires(T a, T b) {
    { a < b } -> same_as<bool>;
};
template <class T> concept nt = requires(T a) { { a + a } noexcept; };
template <class T> concept big = requires { requires sizeof(T) > 2; };
struct S {
    using type = int;
};
struct E {};
static_assert(has_type<S> && !has_type<int>);
static_assert(addable<int> && !addable<int *>);
static_assert(less<int> && less<int *>);
static_assert(nt<int>);
static_assert(big<int> && !big<char>);
static_assert(requires { typename S::type; });
template <class T>
    requires has_type<T>
int kind()
{
    return 2;
}
/* [dcl.fct]/5: a parameter of array type substituted is a pointer, in a
   function template and in a requirement-parameter-list */
template <class T> int pointer_size(T a)
{
    return sizeof(a);
}
template <class T> concept incrementable = requires(T a) { a++; };
static_assert(incrementable<int[2]>);
int main()
{
    int values[3];
    return kind<S>() - 2 + pointer_size<int[3]>(values) - sizeof(int *);
}
