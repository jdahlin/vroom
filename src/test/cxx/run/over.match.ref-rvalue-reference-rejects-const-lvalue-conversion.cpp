struct SDValue {
    int n;
    SDValue() = default;
    SDValue(int k) : n(k) {}
    bool operator==(const SDValue &o) const { return n == o.n; }
};
struct SDUse {
    SDValue Val;
    SDUse() = default;
    SDUse(const SDUse &) = delete;
    operator const SDValue &() const { return Val; }
};
template <class T> struct Set {
    int hits;
    int insert(const T &v) { hits += 1; return v.n; }
    int insert(T &&v) { hits += 100; return v.n; }
    template <class It> void insert(It a, It b) {}
};
int main() {
    SDUse u;
    u.Val.n = 5;
    Set<SDValue> s;
    s.hits = 0;
    int r = s.insert(u);
    return r == 5 && s.hits == 1 ? 0 : 1;
}
