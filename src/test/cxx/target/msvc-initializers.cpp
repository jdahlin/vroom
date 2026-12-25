/* Microsoft's ABI: the initializers that run before main, CU, and when a
   thread starts, DU (suite-cxx-target.cpp): two, an inline variable's, one
   and a static data member's; one and an inline variable's */
int f();
int first = f();
int second = f();
inline int shared = f();
int third = f();
template <class T> struct A {
    static T value;
};
template <class T> T A<T>::value = f();
int use()
{
    return A<int>::value;
}
thread_local int each = f();
inline thread_local int shared_each = f();
