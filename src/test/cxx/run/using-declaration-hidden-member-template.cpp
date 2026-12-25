/* cxx-run-flags: -std=c++20 */
// [namespace.udecl]/14: a member function template hides the base's of the same
// name, parameter types and template head that a using-declaration names.
struct B {
    template <class T> int f(T) { return 1; }
    template <class T> int f(T, T) { return 2; }
};
struct D : B {
    using B::f;
    template <class T> int f(T) { return 3; }
};

int main() { return D().f(0) != 3 || D().f(0, 0) != 2; }
