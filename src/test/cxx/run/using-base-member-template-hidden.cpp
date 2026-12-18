// [namespace.udecl]/14: a derived class's member function template hides the
// base's with the same name, parameter-type-list and template-head
// (V8's BytecodeGenerator::Emit over BytecodeWriter::Emit)
struct B {
    template <int N, class... A> int Emit(A... a) { return 1; }
    template <class T> int Emit(T v, int off) { return 2; }
};
struct D : B {
    template <int N, class... A> int Emit(A... a) { return 3; }
    using B::Emit;
    int f(int r) { return Emit<3>(r); }
    int g(int r) { return Emit(r, 5); }
};
int main()
{
    D d;
    if (d.f(1) != 3)
        return 1;
    if (d.g(1) != 2)
        return 2;
    return 0;
}
