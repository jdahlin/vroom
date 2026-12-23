/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.inst]: a definition instantiated because an operand, a requirement,
   a default argument or a default member initializer needs it is in none of
   them: what is wrong in it is an error, of its own */
struct Inc;
template <class T> Inc g(T);
template <class T> auto in_decltype(T t) { return noexcept(g(t)); }
template <class T> auto h(T t) -> decltype(in_decltype(t));
int h(...);
int x = h(1);

consteval int k(int p) { return p; }
template <class T> auto in_argument(T t)
{
    T z = t;
    return k(z);
}
void f(int a = in_argument(1));

template <class T> auto in_member(T t)
{
    T z = t;
    return k(z);
}
struct S {
    int a = in_member(1);
};
