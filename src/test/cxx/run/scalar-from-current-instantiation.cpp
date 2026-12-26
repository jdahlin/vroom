/* cxx-run-flags: -std=c++20 */
/* [class.conv.fct]/2, [dcl.init]/17.7: a scalar direct-initialized from an object of the class template being defined, by
   its explicit conversion function */
template <class T> struct Optional {
    bool has = false;
    Optional() = default;
    Optional(T) : has(true) {}
    Optional(const Optional &o) : has(o) {}
    Optional(Optional &&o) : has{o} {}
    explicit operator bool() const { return has; }
    bool same(const Optional &o)
    {
        bool other(o);
        return other == static_cast<bool>(*this);
    }
};
struct Other {
    explicit operator bool() const { return true; }
};
template <class T> struct Taken {
    bool h;
    Taken(T &t) : h(t) {}
};
int main()
{
    Optional<int> a(1), b(a), c(static_cast<Optional<int> &&>(b)), d;
    Other o;
    return !c.has || !c.same(a) || c.same(d) || !Taken<Other>(o).h;
}
