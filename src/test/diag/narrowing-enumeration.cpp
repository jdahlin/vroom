/* diag-vxx-flags: -std=c++20 */
/* [dcl.init.list]/7: from an unscoped enumeration, a pointer to member, an
   array and a function */
enum E { a, big = 0x7fffffff, h = 300 };
struct S {
    int m;
};
E e;
int S::*p;
int array[2];
void function();
float f1{e};
float f2{big};
signed char c1{e};
signed char c2{h};
bool b1{p};
bool b2{array};
bool b3{function};
template <class T, T V> struct Q {
    signed char t{V};
};
Q<E, h> q;
