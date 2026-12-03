// [expr.prim.lambda.closure]/2: the closure type of a lambda in a
// constructor template is declared in that constructor, even when the
// constructor is instantiated while a default member initializer of
// another class is analysed; its body has the access of a member of P,
// a friend of O (LLVM's LibraryOptionsParser).
struct O {
  private:
    friend class P;
    static const int Default;
};
const int O::Default = 1;

template <class T> struct tag {};

class P {
  public:
    template <class T>
    constexpr P(tag<T>) : c([]() { return &T::Default; }) {}
    const int *(*c)();
};

template <class T> struct R {
    P p{tag<T>{}};
    R() { r = &p; }
    P *r;
};

int main() {
    R<O> r;
    return *r.r->c() - 1;
}
