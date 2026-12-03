// [over.ics.list]: a candidate's sequence from a braced list is formed
// whatever narrowing its constructor would do (size_t into const unsigned &
// here); only the call of the candidate chosen checks it.  The pair
// overloads win over the template ones ([over.match.best]/2.4: LLVM's
// DenseMap::insert({key, size}) beside its DenseMapPair overloads).
typedef unsigned long size_t;

template <class K, class V> struct pair {
    K first;
    V second;
    template <class U1, class U2>
    pair(U1 &&a, U2 &&b) : first(static_cast<U1 &&>(a)), second(b) {}
};

template <class K, class V> struct DP {
    K first;
    V second;
    DP(const K &k, const V &v) : first(k), second(v) {}
    DP(K &&k, V &&v) : first(k), second(v) {}
};

template <class K, class V> struct DM {
    int insert(const pair<K, V> &) { return 1; }
    int insert(pair<K, V> &&p) { return 2 + static_cast<int>(p.second); }
    template <class B = DP<K, V>> int insert(const DP<K, V> &) { return 30; }
    template <class B = DP<K, V>> int insert(DP<K, V> &&) { return 40; }
};

int main(int argc, char **) {
    DM<unsigned long, unsigned> m;
    unsigned long id = 7;
    size_t n = static_cast<size_t>(argc);
    return m.insert({id, n}) == 3 ? 0 : 1;
}
