/* [abi:mangle.template-arg] in a requires-clause ([impl.clang]'s Q): a
   non-type template parameter named as a concept's argument is an
   expression, X <template-param> E; a type parameter is a type */
template <int I> concept big = I >= 4;
template <class T> concept wide = sizeof(T) > 2;
template <int I> requires big<I> int g() { return I; }
template <class T, int I> struct B {
    static int h() requires big<I> { return 1; }
    static int k() requires wide<T> { return 2; }
};
int x = g<5>() + B<int, 6>::h() + B<int, 6>::k();
// MANGLE: _Z1gILi5EQ3bigIXT_EEEiv
// MANGLE: _ZN1BIiLi6EE1hEvQ3bigIXT0_EE
// MANGLE: _ZN1BIiLi6EE1kEvQ4wideIT_E
