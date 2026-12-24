/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.typedef]/6: a typedef-name declared twice, of types the template's
   arguments decide, is checked where it is instantiated */
template <class T, class U> int block()
{
    using A = T;
    using A = U;
    typedef int B;
    typedef T B;
    return sizeof(A) + sizeof(B);
}
int same = block<int, int>();
int other = block<int, long>();
template <class T, class U> struct member {
    using A = T;
    using A = U;
};

/* a template-id of no declaration, void through an ellipsis, a constrained
   guide (CWG2707) and braced template arguments (CWG2450) */
bool undeclared()
{
    if (nothing<int>)
        return true;
    return false;
}
void nothing_yet();
int variadic(...);
int passes = variadic(nothing_yet());

template <class T> struct holder {
    holder(T, T);
    int kind;
};
template <class T> holder(T, T) -> holder<long> requires(sizeof(T) == 4);
template <class T> int kind(holder<T>);
int guided = kind<long>(holder(1, 2));
struct pair {
    int a, b;
};
template <pair P> constexpr int sum = P.a + P.b;
static_assert(sum<{1, 2}> == 3);

/* P2513R4 */
const char narrow[] = u8"text";
const unsigned char bytes[] = {u8"text"};
const signed char refused[] = u8"text";
