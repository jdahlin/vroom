// [dcl.constinit]: a constant constructor whose member points into a
// sibling array member of the object under initialization (absl::Flag's
// buffer pointer), emitted as data with a relocation to the object itself.
struct Masked {
    const void *p;
    constexpr Masked(const void *q) : p(q) {}
};
struct Base {
    Masked value;
    constexpr explicit Base(const void *q) : value(q) {}
};
struct Derived : Base {
    constexpr Derived() : Base(&buffer[0]) {}
    alignas(8) char buffer[32]{};
};
struct Own {
    constexpr Own() : self(&arr[1]), plain(arr) {}
    const void *self;
    const int *plain;
    int arr[4]{1, 2, 3, 4};
};

constinit Derived d;
constinit Own o;

int main()
{
    if (d.value.p != &d.buffer[0])
        return 1;
    if (o.self != &o.arr[1] || o.plain != &o.arr[0])
        return 2;
    return o.arr[3] == 4 ? 0 : 3;
}
