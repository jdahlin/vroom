// [basic.lookup.classref]/4: in member access `obj.Base::f()`, the parser must
// accept a nested-name-specifier whose first component is not declared in the
// enclosing scope (e.g. a base class of a dependent object expression).

namespace inner {
struct Base {
    int f() const { return 42; }
};
struct Derived : Base {
    int f() const { return 0; }
};
} // namespace inner

template <typename T> int call_base(const T &x) { return x.Base::f(); }

int main() { return 0; }
