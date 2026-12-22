/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.spec], [dcl.stc], [dcl.constinit]: each form of declaration
   refuses the specifiers its plain counterpart does */
struct Fields {
    explicit int a : 3;
    explicit int : 3;
    extern int b : 3;
    thread_local int c : 3;
    constinit int d : 3;
};

template <virtual int N> struct V {};
template <explicit int N> struct E {};
template <friend int N> struct F {};
template <constinit int N> struct C {};

template <class T> virtual int v = 0;
template <class T> mutable int m = 0;
template <class T> int &r;

template <class T> virtual void f();
template <class T> constinit void g();

struct Friends {
    friend constinit void h();
};
