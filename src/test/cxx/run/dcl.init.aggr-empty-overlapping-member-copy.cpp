// [dcl.init.aggr]/4.2, [intro.object]/8: an aggregate's empty
// [[no_unique_address]] member copy-initialized from an lvalue copies no
// byte: it shares its address with the member before it (absl's
// EqualElement{key, eq_ref()}, whose stored key lost its low byte, so that
// no absl hash table lookup in V8 found its key)
struct equal {
    bool operator()(const int &a, const int &b) const { return a == b; }
};
const equal &equal_ref() {
    static equal e;
    return e;
}
template <class K, class E> struct element_equal {
    template <class K2> bool operator()(const K2 &lhs) const {
        return eq(lhs, rhs);
    }
    K rhs;
    [[no_unique_address]] E eq;
};
struct empty {};
struct after {
    int value;
    [[no_unique_address]] empty e;
};
struct before {
    [[no_unique_address]] empty e;
    int value;
};
int main() {
    int key = 0x12345678;
    element_equal<int, equal> m{key, equal_ref()};
    if (m.rhs != key || !m(key))
        return 1;
    const empty source{};
    const empty &r = source;
    after a{key, r};
    before b{r, key};
    after c{key, empty{}};
    return a.value != key || b.value != key || c.value != key;
}
