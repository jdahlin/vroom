// [dcl.type.auto.deduct]/2: auto L = {first, o...} deduces
// std::initializer_list<U> from every element of the pack expansion too
// (LLVM's LogicalView formatAttributes).
typedef decltype(sizeof 0) size_t;
namespace std {
template <class E> class initializer_list {
    const E *b;
    size_t n;
    constexpr initializer_list(const E *b, size_t n) : b(b), n(n) {}

  public:
    constexpr size_t size() const { return n; }
    constexpr const E *begin() const { return b; }
    constexpr const E *end() const { return b + n; }
};
} // namespace std

struct S {
    S(const char *p) : p(p) {}
    const char *p;
};

template <class... A> int f(const S first, A... o) {
    const auto L = {first, o...};
    int n = 0;
    for (const S &s : L)
        n += s.p[0];
    return n + static_cast<int>(L.size()) * 1000;
}

int main() {
    if (f(S("a"), S("b"), S("c")) != 'a' + 'b' + 'c' + 3000)
        return 1;
    if (f(S("a")) != 'a' + 1000)
        return 2;
    return 0;
}
