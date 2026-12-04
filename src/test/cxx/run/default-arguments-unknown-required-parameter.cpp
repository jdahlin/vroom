/* [dcl.fct.default]/4, [temp.inst]/3: a constructor whose default arguments are ill-formed for the class's arguments (unordered_map(n, hf = hasher(), eql = key_equal()) with a key_equal that has no default constructor) still needs its first argument: no candidate for a default construction (llvm's RDFLiveness SubMap in a pair) */
/* cxx-run-flags: -std=c++17 */
struct Hash {
    unsigned operator()(int v) const { return static_cast<unsigned>(v); }
};
struct Equal {
    explicit Equal(int bias) : bias(bias) {}
    bool operator()(int a, int b) const { return a + bias == b + bias; }
    int bias;
};
template <class H, class E> struct Map {
    H hash;
    E equal;
    int buckets;
    Map() : equal(0), buckets(0) {}
    explicit Map(int n, const H &h = H(), const E &e = E()) : hash(h), equal(e), buckets(n) {}
};
template <class T> struct is_default_constructible {
    static constexpr bool value = __is_constructible(T);
};
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <class A, class B> struct pair {
    A first;
    B second;
    template <class U = A, typename enable_if<is_default_constructible<U>::value && is_default_constructible<B>::value, int>::type = 0>
    pair() : first(), second() {}
    pair(const A &a, const B &b) : first(a), second(b) {}
};
int main()
{
    static_assert(is_default_constructible<Map<Hash, Equal>>::value, "");
    pair<int, Map<Hash, Equal>> p;
    pair<int, Map<Hash, Equal>> q(1, Map<Hash, Equal>(7, Hash(), Equal(1)));
    return p.second.buckets == 0 && q.second.buckets == 7 && q.second.equal(2, 2) ? 0 : 1;
}
