/* [expr.new]/25, [class.member.lookup]: the operator delete a new-expression
   may call is looked up in the class: found in two bases is an error, though
   none suitable is not */
/* diag-differs: clang adds notes at the two declarations */
struct A {
    static void operator delete(void *);
};
struct B {
    static void operator delete(void *);
};
struct C : A, B {
    C() {}
};
void f()
{
    new C();
}
