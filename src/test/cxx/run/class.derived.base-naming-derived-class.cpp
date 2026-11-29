/* [class.derived]/2, [temp.inst]/2: a base that is a specialization naming
   the class being defined is instantiated for the base-clause (V8's
   FixedInputNodeTMixin of NodeTMixin<Node, Derived>) */
struct node {
    int a;
};
template <class B, class D> struct mix : public B {
    int b;
};
template <class D> using node_t = mix<node, D>;
struct x : mix<node_t<x>, x> {};
template <class D> struct control : mix<mix<node, D>, D> {};
struct y : control<y> {};

int main()
{
    x one;
    y two;
    one.a = 1;
    one.b = 2;
    two.a = 3;
    mix<node, x> &inner = one;
    inner.b = 4;
    return one.a + one.b + inner.b + two.a != 10;
}
