/* [temp.inst]/3: what instantiating a class's member declarations rejects */
/* diag-vxx-flags: -std=c++20 -fsema2 */
template <class T> struct Collapse {
    void f(T);
    void f(int);
};
Collapse<int> collapse;
template <class T> struct Templates {
    template <class U> void f(U, T);
    template <class U> void f(U, int);
};
Templates<int> templates;
template <class T> struct Defaults {
    template <class U = typename T::type> struct A;
};
Defaults<int> defaults;
template <class T> struct Alias {
    template <class U> using A = typename T::type;
};
Alias<int> alias;
template <class T> struct Variable {
    template <class U> static typename T::type v;
};
Variable<int> variable;
struct Final final {};
template <class T> struct Derived : T {};
Derived<Final> final_base;
struct Base {};
template <class T> struct Twice : T, Base {};
Twice<Base> twice;
template <class T> struct Array {
    T f();
};
Array<int[2]> array;
template <class T> struct Own {
    Own<T> m;
};
Own<int> own;
