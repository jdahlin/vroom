// [temp.inst]/4: OB<X>::OB() = default, defined out of its class, whose
// member's default constructor is a template (libc++'s unique_ptr):
// instantiating that constructor template must not take the deferral meant
// for OB's member, which defined OB<X>::OB twice (LLVM's OwningBinary).
template <class T> struct UP {
    template <bool D = true> constexpr UP() noexcept : p() {}
    T *p;
};

template <class T> class OB {
    UP<T> b;

  public:
    OB();
    T *get() const { return b.p; }
};

template <class T> OB<T>::OB() = default;

struct X {};

int main() {
    OB<X> h;
    return h.get() != nullptr;
}
