/* [over.call.func]/3, [basic.lookup.argdep]/1: (f)(a) calls the overload
   set f names, without argument-dependent lookup (googletest's
   (VoidifyPointer)(ptr.get())) */
inline const void *vp(const void *p) { return p; }
inline const void *vp(volatile const void *) { return nullptr; }
template <class P> const void *show(const P &p) { return (vp)(p.get()); }
struct sp {
    int *q;
    int *get() const { return q; }
};
int pick(const void *) { return 0; }
int pick(long) { return 2; }
namespace n {
struct s {
    operator const void *() const { return this; }
};
int pick(s) { return 1; }
} // namespace n
template <class T> int pick_of(T t) { return (pick)(t); }
int main()
{
    int x = 0;
    sp s{&x};
    if (show(s) != &x || (vp)(&x) != &x)
        return 1;
    if ((pick)(n::s{}) != 0 || pick_of(n::s{}) != 0 || pick(n::s{}) != 1)
        return 2;
    return 0;
}
