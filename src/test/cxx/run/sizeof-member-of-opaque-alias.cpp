/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [expr.sizeof]/1: sizeof(Z::x) and alignof(Z::x), where Z is an alias of a
// type the parser cannot look into: x may be a type or a member.
template <class T> struct S {
    using V = T;
    static short n[3];
};
template <class T> struct remove {
    using type = T;
};
template <class T> using remove_t = typename remove<T>::type;
using Z = remove_t<S<double>>;
unsigned long of_type() { return sizeof(Z::V); }
unsigned long of_member() { return 2 * sizeof(Z::n); }
unsigned long aligned() { return alignof(Z::V); }

int main()
{
    return of_type() != 8 || of_member() != 12 || aligned() != alignof(double);
}
