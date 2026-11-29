/* [temp.deduct.funcaddr], [temp.variadic]/4: explicit arguments past a
   trailing pack's position are its elements when a target type takes the
   template-id's address */
template <class T> struct Fwd { using type = T &&; };
template <class Obj, class R, class... Args>
R Invoke(void *p, typename Fwd<Args>::type... args) { return (*static_cast<Obj *>(p))(static_cast<Args &&>(args)...); }
template <class Sig> struct Ref;
template <class R, class... Args> struct Ref<R(Args...)> {
    template <class F> Ref(F &f) : inv(&Invoke<F, R, Args...>), obj(&f) {}
    R operator()(Args... a) const { return inv(obj, static_cast<Args &&>(a)...); }
    R (*inv)(void *, typename Fwd<Args>::type...);
    void *obj;
};
struct Add { int operator()(int a, int b) { return a + b; } };
struct One { int operator()() { return 1; } };
int main() { Add f; One g; Ref<int(int, int)> r(f); return r(2, 3) != 5; }
