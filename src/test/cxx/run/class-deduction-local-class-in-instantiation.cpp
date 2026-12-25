/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/1.2: C x = object; in a function that is no
// specialization, analysed while a function template is instantiated: a member
// function of its local class.
template <class T> struct Ref {
    Ref(T *p) : p(p) {}
    Ref(const Ref &o) : p(o.p) {}
    T *operator->() const { return p; }
    explicit operator bool() const { return p; }
    T *p;
};
struct Group { int n; int get() const { return n; } };
template <class T> int ask(Ref<T> g)
{
    struct Holder {
        Ref<Group> m;
        int read() const
        {
            if (Ref r = m)
                return r->get();
            return 0;
        }
        int direct() { return Ref{m}->get(); }
    } h{g};
    return h.read() + h.direct();
}
int main()
{
    Group g{21};
    return ask<Group>(&g) != 42;
}
