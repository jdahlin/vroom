/* [temp.deduct.type]/8: a pointer to member function is no T U::* of an object member */
extern "C" int printf(const char*,...);
struct O { void sig(int){} int m; };
template <class F> int conn(const O *s, F O::*signal, void (*slot)(int)) {
    void **a = reinterpret_cast<void **>(&signal); void **b = reinterpret_cast<void**>(&slot);
    return a != 0 && b != 0; }
template <class T> struct FP; template <class C, class R, class... A> struct FP<R (C::*)(A...)> { typedef C Object; static const int n = sizeof...(A); };
struct Base {
 template <class F1, class F2> static inline int connect(const typename FP<F1>::Object *s, F1 signal, F2 &&slot) {
   return reinterpret_cast<void **>(&signal) != nullptr; }
 template <class F1, class F2> static inline int connect2(const typename FP<F1>::Object *s, F1 signal, F2 slot) {
   return reinterpret_cast<void **>(&signal) != nullptr && reinterpret_cast<void **>(&slot) != nullptr; }
};
int main() { O o; printf("%d %d %d\n", conn(&o, &O::sig, 0), Base::connect(&o, &O::sig, [](int){}), Base::connect2(&o, &O::sig, &O::sig)); }
