// static_cast<B&&>(D()): the reference binds the base subobject of the temporary
struct B { int b; B() : b(3) {} virtual ~B() { ++count; } static int count; int get() const { return b; } };
int B::count = 0;
struct D : B { int d; D() : d(4) {} };
int take(B &&r) { return r.get(); }
int main() {
    int v = take(static_cast<B &&>(D()));
    int w = take(static_cast<B &&>(D())) + take(static_cast<B &&>(D()));
    return v == 3 && w == 6 && B::count == 3 ? 0 : 1;
}
