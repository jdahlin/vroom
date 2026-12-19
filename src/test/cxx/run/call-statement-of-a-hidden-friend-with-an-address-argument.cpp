/* cxx-run-flags: -std=c++20 */
// [basic.lookup.argdep], [class.friend]/11: sfr(&y); names a hidden friend function,
// which is no type, so the statement is a call (not a declaration of a reference y)
// (boost smart_ptr shared_from_raw_test5).
namespace n {
template<class T> struct sp { T *p; };
template<typename T> sp<T> sfr(T *);
class B {
    int v = 7;
    template<typename T> friend sp<T> sfr(T *);
};
template<typename T> sp<T> sfr(T *p) { return sp<T>{p}; }
}
struct Y : n::B {};
int main()
{
    Y y;
    sfr(&y);
    return 0;
}
