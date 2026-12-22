/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.mem.func]/1: a member of a class template defined outside it, on
   clang's lines */
template<class T> struct B {
    typedef int size_type;
    void f(size_type);
    void g();
};
template<class T> void B<T>::f(long) {}
template<class T> void B<T>::h() {}
template<class T> void B<T>::g() {}
template<class U> void B<U>::g() {}
template<class T> struct C { void f(); };
template<class T = int> void C<T>::f() {}
