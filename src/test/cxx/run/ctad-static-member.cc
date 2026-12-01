// [dcl.type.class.deduct]/1: class template argument deduction for a static
// data member with an in-class initializer.

template <typename T, unsigned long N> struct Array {
    T data[N];
};

template <typename T, typename... U> Array(T, U...) -> Array<T, 1 + sizeof...(U)>;

struct S {
    static constexpr Array vals = {10, 20, 30};
};

int main() { return S::vals.data[2] == 30 ? 0 : 1; }
