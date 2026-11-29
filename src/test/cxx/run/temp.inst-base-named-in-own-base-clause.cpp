// [temp.inst]/2: a specialization named with the class being defined as an
// argument, then used as a base within that class's base-clause, is
// instantiated there (V8's maglev node mixins)
extern "C" int printf(const char *, ...);

struct Value {
    int v = 3;
};
template <class Base, class Derived> struct Mix : Base {
    int get() const { return this->v + Derived::kAdd; }
};
template <class Base, class Derived> struct Fixed : Mix<Base, Derived> {};
template <class Derived> using ValueT = Mix<Value, Derived>;
template <class Derived> using FixedValueT = Fixed<ValueT<Derived>, Derived>;

struct Identity : FixedValueT<Identity> {
    static const int kAdd = 4;
};
struct Direct : Mix<Mix<Value, Direct>, Direct> {
    static const int kAdd = 5;
};

int main()
{
    Identity i;
    Direct d;
    printf("%d %d\n", i.get(), d.get());
}
