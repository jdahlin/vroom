/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.dep.type] template-ids of dependent arguments: the
   current instantiation (Box, Box<T> inside Box), Box<T *> and Arr<T, N>
   as member types, instantiated with the class; [temp.deduct.type]/8
   TT<T> and TT<T, i> deduced from a specialization; [temp.dep.expr]/5
   member calls on an object of a dependent class; mem-initializers of a
   dependent type ([class.base.init]); a member function the pattern calls
   instantiated ([temp.inst]/4).  The exit status is the number of wrong
   values */
template <class T> struct Box {
    T v;
    Box(T x) : v(x) {}
    Box copy() const { Box b(v); return b; }
    Box<T> same() const { return copy(); }
    T get() const { return v; }
};
template <class T, int N> struct Arr {
    T a[N];
    int size() const { return N; }
};
template <class T> struct Pair {
    Box<T> first;
    Box<T *> second;
    Pair(T x, T *p) : first(x), second(p) {}
};
template <class T> T unbox(const Box<T> &b) { return b.get(); }
template <class T, int N> int count(const Arr<T, N> &) { return N; }
int main() {
    int wrong = 0;
    Box<int> b(4);
    wrong += b.same().get() != 4;
    wrong += unbox(b) != 4;
    Box<long> l(5);
    wrong += unbox(l) != 5;
    int x = 7;
    Pair<int> p(3, &x);
    wrong += p.first.get() != 3;
    wrong += *p.second.get() != 7;
    Arr<char, 6> a;
    wrong += count(a) != 6;
    wrong += a.size() != 6;
    return wrong;
}
