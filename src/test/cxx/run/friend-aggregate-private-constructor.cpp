/* [class.friend]/2, [dcl.init.aggr]: an aggregate that is a friend of its
   base copies and braces it, whatever other private constructors the base
   has (V8's HeapType : ValueTypeBase) */
class B {
    int v;
    friend struct D;
    constexpr B(int x) : v(x) {}
public:
    int get() const { return v; }
};
struct D : B {
    static D make(int x) { return D{B(x)}; }
    static D braced(int x) { return D{{x}}; }
};
int main() { D a = D::make(3); D b = a; D c = D::braced(4); return b.get() + c.get() - 7; }
