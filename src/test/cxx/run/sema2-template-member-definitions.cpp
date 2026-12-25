/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem.func]/1: members of a class template defined outside it,
   the parameters named as the definition names them, and the names of
   the class in their declarators */
int destroyed;
template<class T> struct B {
    typedef int size_type;
    T value; size_type n; static int count;
    B(); ~B();
    void set(T v, size_type k);
    size_type get() const;
    T twice() const;
    static size_type three();
    int sum(size_type a, size_type b);
};
template<class T> B<T>::B() : value(), n(1) {}
template<class T> B<T>::~B() { destroyed += n; }
template<class T> void B<T>::set(T v, size_type k) { value = v; n = k; }
template<class U> int B<U>::sum(size_type a, size_type b) { U u = value; size_type r = a + b; return r + int(u); }
template<class T> B<T>::size_type B<T>::get() const { return n; }
template<class V> V B<V>::twice() const { V x = value; return x + x; }
template<class T> inline typename B<T>::size_type B<T>::three() { return 3; }
int main() {
    { B<long> b; b.set(20, 5);
      if (b.get() != 5) return 1;
      if (b.twice() != 40) return 2;
      if (B<long>::three() != 3) return 3;
      if (b.sum(1, 2) != 23) return 4; }
    return destroyed != 5;
}
