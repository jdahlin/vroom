/* [temp.over.link]/5: an alias template given C * or const C &: the out-of-class
   definition's type is its declaration's, the parameter by its position
   (libstdc++'s path::operator+=, __detail::_Path2<_CharT *>) */
template<bool B, class T=void> struct en {};
template<class T> struct en<true,T>{typedef T type;};
template<class T> struct isp { static const bool v=true; };
template<class A,class B> struct andn { static constexpr bool value=true; };
template<class T> using P2 = typename en<andn<isp<T>,isp<T>>::value, int>::type;
struct path { template<class C> P2<C*>& operator+=(C x); template<class C> P2<C>& f(C x); };
template<class C> inline P2<C*>& path::operator+=(const C x) { static int i; return i; }
template<class C> inline P2<C>& path::f(C x) { static int i; return i; }
template<class T> struct vec{};
struct q { template<class C> P2<vec<C>>& f(C x); template<class C> P2<const C&>& g(C x);};
template<class D> inline P2<vec<D>>& q::f(D x) { static int i; return i; }
template<class D> inline P2<const D&>& q::g(D x) { static int i; return i; }
int main()
{
    path p;
    q r;
    p += 'c';
    p.f(1);
    r.f(1);
    r.g(1);
    return 0;
}
