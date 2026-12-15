/* [class.copy.ctor]/10, [over.match.funcs]/8: a constrained defaulted move constructor defined as deleted is
   ignored by overload resolution, so the earlier move constructor is used */
struct M {
    M() {}
    M(const M &) {}
    M(M &&) = delete;
};
template <class T> struct Y {
    M m;
    int n;
    Y() : n(1) {}
    Y(Y &&o) : m(o.m), n(o.n + 10) {}
    Y(Y &&) requires(sizeof(T) > 0) = default;
};
int main()
{
    Y<int> a;
    Y<int> b(static_cast<Y<int> &&>(a));
    return b.n == 11 ? 0 : 1;
}
