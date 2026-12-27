/* what core-arch-abi.rs calls, and calls it */
typedef long long Vector __attribute__((vector_size(16)));

struct Holder {
    Vector in;
};
struct Beside {
    Vector first, second;
};
Vector rust_add(Vector a, int n, Vector b);
struct Holder rust_holder(struct Holder a, struct Beside b);

Vector c_add(Vector a, int n, Vector b)
{
    return a + b + n;
}
struct Holder c_holder(struct Holder a, struct Beside b)
{
    a.in = a.in + b.first - b.second;
    return a;
}
long long c_calls(void)
{
    const Vector one = {2, 1}, two = {40, 30};
    struct Holder h = {rust_add(one, 100, two)};
    struct Beside b = {two, one};
    h = rust_holder(h, b);
    return h.in[0] * 1000 + h.in[1];
}
