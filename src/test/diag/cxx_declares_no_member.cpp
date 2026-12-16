/* Definitions of what the class or namespace does not declare: a destructor
   with a parameter ([class.dtor]), the global namespace's f, which a
   using-declaration only introduced there ([dcl.meaning]/1) */
template <class T> struct A {
    ~A();
};
template <> A<int>::~A(int);

namespace N
{
template <class T> void f(T);
void f(int);
} // namespace N
using N::f;
void ::f(int)
{
}
