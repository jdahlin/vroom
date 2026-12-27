// [dcl.attr.grammar]/6: clang::noescape on a parameter and
// clang::preferred_type on a bit-field change nothing: a class template with
// such members stays complete (WebKit's FixedVector and pas_segregated_page).
// Nor do GNU attributes after a class template's body (its Ref, for Swift).
enum class mode : unsigned char { off, on };
template <class T> struct table {
    T values[2];
    [[clang::preferred_type(mode)]] unsigned state : 1;
    [[clang::preferred_type(bool)]] unsigned full : 1;
    template <class F> T sum([[clang::noescape]] F &&f) const
    {
        return f(values[0]) + f(values[1]);
    }
    static T first([[clang::noescape]] const T *p) { return *p; }
} __attribute__((swift_attr("Escapable"))) __attribute__((swift_attr("import")));
static_assert(sizeof(table<int>) == 12);

int main()
{
    table<int> t = {{3, 4}, 1, 0};
    if (static_cast<mode>(t.state) != mode::on || t.full)
        return 1;
    return t.sum([](int v) { return v * 2; }) + t.first(t.values) != 17;
}
