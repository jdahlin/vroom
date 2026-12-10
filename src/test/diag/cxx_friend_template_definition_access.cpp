/* [class.access]/6: the types of a friend function template's definition
   outside the class name the class's private members as its friend
   ([temp.friend]/1) */
/* diag-differs: clang adds a note at the typedef */
class A {
  typedef int I;
  template<typename T> friend I g(I i);
};
template<typename T> A::I g(A::I i) { return i; }
template A::I g<A::I>(A::I i);
A::I h();
