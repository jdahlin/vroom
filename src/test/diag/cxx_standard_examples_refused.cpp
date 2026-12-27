/* what the standard's examples call ill-formed, each accepted by sema2 once; each on the line clang refuses */

/* [class.access.spec]/4 */
namespace redeclared_access
{
struct S {
    class A;
    enum E : int;
    template <class T> class C;

  private:
    class A {};
    enum E : int { e0 };
    template <class T> class C {};
};
} // namespace redeclared_access

/* [class.base.init]/4 */
namespace both_bases
{
struct A { A(); };
struct B : public virtual A {};
struct C : public A, public B { C(); };
C::C() : A() {}
} // namespace both_bases

/* [dcl.init.ref]/5.4 */
namespace const_result
{
struct Banana {};
struct Enigma { operator const Banana(); };
void g(Banana &&);
void f()
{
    Banana &&b = Enigma();
    g(Enigma());
}
} // namespace const_result

/* [dcl.link]/6 */
int variable;
extern "C" int function();
namespace c_names
{
extern "C" int variable();
extern "C" int function;
extern "C" int defined() { return 1; }
} // namespace c_names
namespace c_names_again
{
extern "C" int defined() { return 1; }
} // namespace c_names_again
extern "C" int defined() { return 2; }

/* [dcl.link]/8 */
extern "C" static void internal();

/* [namespace.udecl]/14 */
namespace block_function
{
void f(int);
}
void block()
{
    using block_function::f;
    void f(int);
}

/* [namespace.udecl]/16: the implicit object is no one A */
namespace ambiguous_object
{
struct A { int x(); };
struct B : A {};
struct C : A { using A::x; int x(int); };
struct D : B, C { using C::x; int x(double); };
int f(D *d) { return d->x(); }
} // namespace ambiguous_object

/* [expr.prim.lambda.capture]/9 */
void default_arguments()
{
    int i = 1;
    void copies(int = ([i] { return 0; })());
    void refers(int = ([&i] { return 0; })());
}

/* [temp.class.spec]/9.1 */
template <class T, T t> struct Constant {};
template <class T> struct Constant<T, 1>;

/* [temp.deduct.call]/3 */
template <class T> struct Guided {
    template <class U> Guided(T &&, U &&, int *);
    Guided(T &&, int *);
};
template <class T> Guided(T &&, int *) -> Guided<T>;
int i;
int *ip;
Guided guided{i, 0, ip};

/* [temp.expl.spec]/18 */
template <class T1> struct Outer {
    template <class T2> struct Inner { void f(); };
};
template <class Y> template <>
void Outer<Y>::Inner<double>::f() {}
