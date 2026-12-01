// [abi:expressions]: a member's requires-clause naming a static data member
// of its class template.
template <bool K> struct Q {
    static constexpr bool kBound = K;
// MANGLE: _ZN1QILb1EE8DisallowEvQL_ZN1Q6kBoundEE
    void Disallow() requires kBound {}
// MANGLE: _ZN1QILb1EE3runEvQL_ZN1Q6kBoundEE
    void run() requires kBound { Disallow(); }
};
void f(Q<true> &q) { q.run(); }
