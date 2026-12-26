/* [expr.mptr.oper] in a signature: ->* (pm) and .* (ds) whose operands no
   template parameter of the function decides (gmock's InvokeMethodAction) */
template <class T> T &&passed(T &);
struct Base {
    int number(int) { return 1; }
    int data;
};
struct Derived : Base {};
template <class C, class M> struct Invoke {
    C *const object;
    const M method;
    // MANGLE: _ZNK6InvokeI4BaseMS0_FiiEE5arrowIJiEEEDTclpmdtdefpT6objectdtdefpT6methodspcl6passedIT_Efp_EEEDpRS5_
    // MANGLE: _ZNK6InvokeI7DerivedM4BaseFiiEE5arrowIJiEEEDTclpmdtdefpT6objectdtdefpT6methodspcl6passedIT_Efp_EEEDpRS6_
    template <class... A> auto arrow(A &...args) const -> decltype((object->*method)(passed<A>(args)...)) { return 0; }
    // MANGLE: _ZNK6InvokeI4BaseMS0_FiiEE3dotIiEEDTcldsdedtdefpT6objectdtdefpT6methodfp_EET_
    template <class A> auto dot(A argument) const -> decltype(((*object).*method)(argument)) { return 0; }
};
template <class C, class M> struct Read {
    C *const object;
    const M member;
    // MANGLE: _ZNK4ReadI4BaseMS0_iE3sumIiEEDTplpmdtdefpT6objectdtdefpT6memberfp_ET_
    template <class A> auto sum(A argument) const -> decltype(object->*member + argument) { return 0; }
};
void use(Invoke<Base, int (Base::*)(int)> &i, Invoke<Derived, int (Base::*)(int)> &j, Read<Base, int Base::*> &r, int n)
{
    i.arrow(n);
    j.arrow(n);
    i.dot(n);
    r.sum(n);
}
