/* [dcl.decl]/1: an out-of-class constructor definition with a trailing
   requires-clause between its declarator and its body (V8's TaggedMember) */
template <class T> struct A {
    template <class U> A(U v) requires(sizeof(U) > 1);
    int x;
};
template <typename T>
template <typename U>
A<T>::A(U value)
  requires(sizeof(U) > 1)
{
  x = static_cast<int>(value);
}
int main() { A<int> a(5L); return a.x != 5; }
