/* An explicit instantiation declaration leaves an inline member function's body for inlining, constructors and
 * destructors too, and defines none here; one that is not inline is a call.  [temp.explicit]/14: of an inline
 * function such a declaration "has no other normative effect".
 *
 * Why: V8's FactoryBase<Factory>::isolate(), which returns `this`, was a call in 255 places of one file, and libc++'s
 * string and streams are such classes.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * COUNT: use: _ZN3Box|_ZNK3BoxIiE3get: 0
 * MATCH: use: _ZNK3BoxIiE4sizeEv
 * COUNT: kept: _ZN3BoxIiE6largerEi: 1
 */
template <class T> struct Box {
    T *p;
    Box(T *q);
    ~Box();
    T *get() const { return p; }
    int size() const;
    __attribute__((noinline)) int larger(int x) { return x + *p; }
    static int twice(int x) { return 2 * x; }
};
template <class T> inline Box<T>::Box(T *q) : p(q) {}
template <class T> inline Box<T>::~Box()
{
    p = nullptr;
}
template <class T> int Box<T>::size() const
{
    return 7;
}
extern template struct Box<int>;
extern template struct Box<long>;
extern "C" int use(int *q)
{
    Box<int> b(q);
    return *b.get() + b.size() + Box<long>::twice(4);
}
extern "C" int kept(Box<int> *b)
{
    return b->larger(3);
}
