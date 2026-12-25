/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.func.order]/6, [temp.constr.decl]/3: the type-constraint in a generic
// lambda's template-parameter-list makes its call operator more constrained
// than another lambda's
template <class T> concept Dereferenceable = requires(T t) { *t; };
template <class T> concept Pointer = Dereferenceable<T> && __is_pointer(T);
template <class... F> struct Visitor : F... {
    using F::operator()...;
};
template <class... F> Visitor(F...) -> Visitor<F...>;
template <class... X> int visit(X... values)
{
    int result = 0;
    auto visitor = Visitor{
        [&](const auto &) { result = result * 10 + 1; },
        [&]<Dereferenceable T>(const T &) { result = result * 10 + 2; },
        [&]<Pointer T>(const T &) { result = result * 10 + 3; },
    };
    (..., visitor(values));
    return result;
}
struct Iterator {
    int operator*() const { return 0; }
};
int main()
{
    int i = 0;
    return visit(i, &i, Iterator()) != 132;
}
