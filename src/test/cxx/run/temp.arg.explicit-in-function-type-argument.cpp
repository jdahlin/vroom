/* [temp.arg.explicit]/7: a parameter whose template-parameters are all
   explicitly specified takes implicit conversions, one in the function type
   of a template argument too (V8's Select<BoolT>(c, lambda, generator)). */
template <class S> struct Fn;
template <class R> struct Fn<R()> {
    R (*p)();
    template <class L> Fn(L l) : p(l) {}
    R operator()() const { return p(); }
};
template <class T> struct Node { T v; };
template <class T> using Gen = Fn<Node<T>()>;
struct A {
    template <class T> Node<T> Select(bool c, const Gen<T> &t, const Gen<T> &f) { if (c) return t(); return f(); }
    Node<int> Or(const Gen<int> &r) { return Select<int>(true, [] { return Node<int>{3}; }, r); }
};
int main() { A a; return a.Or([] { return Node<int>{4}; }).v != 3; }
