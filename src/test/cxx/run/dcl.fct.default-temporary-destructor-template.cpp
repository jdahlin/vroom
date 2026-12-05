// A default argument's temporary of a class template specialization that
// nothing else in the translation unit completes: the call destroys it,
// so its destructor is instantiated here ([expr.call]/7, [class.dtor]/15).
template <class T> struct holder {
    T *p;
    holder() : p(new T(7)) {}
    holder(const holder &o) : p(new T(*o.p)) {}
    ~holder() { delete p; }
};
holder<int> make();
int read(int x, holder<int> h = make());
int call(int x) { return read(x); }
holder<int> make() { return holder<int>(); }
int read(int x, holder<int> h) { return x + *h.p; }
int main() { return call(1) == 8 ? 0 : 1; }
