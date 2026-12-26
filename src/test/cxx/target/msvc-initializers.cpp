/* Microsoft's ABI: the initializers that run before main, CU, and when a
   thread starts, DU (suite-cxx-target.cpp): two, an inline variable's, one
   and a static data member's; one and an inline variable's.  Then those with a
   priority, in the sections clang gives them, and a table's entry written by
   hand (the first), which the linker merges when it is as read-only as the others */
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
struct Ordered {
    Ordered();
};
[[gnu::init_priority(101)]] Ordered a;
[[gnu::init_priority(200)]] Ordered b;
[[gnu::init_priority(201)]] Ordered c;
[[gnu::init_priority(400)]] Ordered d;
[[gnu::init_priority(401)]] Ordered e;
void by_hand();
[[gnu::section(".CRT$XCU"), gnu::used]] void (*entry)() = by_hand;
