/* [temp.inst]/15: the noexcept-specifier of a member of a class template
   specialization is instantiated only when needed: an ill-formed one that
   nothing needs is no error (libstdc++'s unique_ptr<void>::operator*). */
template <class T> T &&dv();
template <class T> struct Ref { typedef T &type; };
template <> struct Ref<void> { typedef void type; };
template <class T> struct P {
    T *p;
    typename Ref<T>::type deref() const noexcept(noexcept(*dv<T *>())) { return *p; }
};
int main() { P<void> v; (void)v; P<int> i; int x = 3; i.p = &x; return i.deref() == 3 ? 0 : 1; }
