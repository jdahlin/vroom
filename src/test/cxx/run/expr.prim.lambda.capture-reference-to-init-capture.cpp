// [expr.prim.lambda.capture]/6, /12: an inner [&] lambda refers to the outer
// lambda's init-capture, const in a lambda that is not mutable: *Service is
// still a modifiable Svc (the pointer is const, not what it points to;
// clang's DependencyScanningWorker.cpp).
struct Svc {
    int n = 4;
};
int use(Svc &s) { return ++s.n; }
template <class F> int run(F f) { return f(); }
int main()
{
    Svc service;
    auto outer = [Service = &service] {
        return run([&] { return use(*Service); });
    };
    if (outer() != 5 || service.n != 5)
        return 1;
    int count = 1;
    auto counting = [c = count]() mutable {
        run([&] { return ++c; });
        return c;
    };
    if (counting() != 2 || counting() != 3 || count != 1)
        return 2;
    return 0;
}
