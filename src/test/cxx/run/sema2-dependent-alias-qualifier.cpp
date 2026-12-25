/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.qual], [temp.dep.expr]/5: x.B::m where B is a typedef-name of a
// dependent type, in a class template
template<class K> struct Eq { K obj; };
template<class K> struct Base { Eq<K> eq; typedef Eq<K> code_base; };
template<class K> struct H : Base<K> {
    typedef Base<K> base_t;
    void swap(H &x) {
        K t = base_t::eq.obj;
        base_t::eq.obj = x.base_t::eq.obj;
        x.base_t::eq.obj = t;
    }
    K get(H &x) const { return x.base_t::eq.obj + 10 * this->base_t::eq.obj; }
    K through(H *x) const { return x->base_t::eq.obj; }
};
int main()
{
    H<int> a, b;
    a.eq.obj = 1;
    b.eq.obj = 2;
    a.swap(b);
    if (a.eq.obj != 2 || b.eq.obj != 1)
        return 1;
    return a.get(b) == 21 && a.through(&b) == 1 ? 0 : 2;
}
