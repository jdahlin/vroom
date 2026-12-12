// [class.access]/6: the parameter types of a friend member function's
// definition outside the class name the befriending class's private types.
struct A {
    int test0(int);
};
class B {
    typedef int private_type;
    friend int A::test0(int);
};
int A::test0(B::private_type x) { return x - 3; }
int main() { return A().test0(3); }
