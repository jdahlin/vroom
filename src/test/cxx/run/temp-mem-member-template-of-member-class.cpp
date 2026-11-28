/* [temp.mem]/1: a member function template of a member class of a class
   template, defined outside: template<class R> template<class A> D<R>::P::f */
template <class R> struct D {
  struct P {
    int v;
    template <class A, class B> P(A a, B b);
    template <class A> int get(A a);
  };
};
template <class R>
template <class A, class B>
D<R>::P::P(A a, B b) : v(a + b) {}
template <class R>
template <class A>
int D<R>::P::get(A a) { return v + a; }
int main() { D<int>::P p(1, 2); return p.get(3) - 6; }
