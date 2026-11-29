/* [stmt.if]/2, [stmt.pre]/4: a constexpr if whose condition is a
   declaration: the declared variable's converted value chooses, the variable
   is usable in the substatement (V8's instance-type-inl.h). */
template <class T> struct Opt {
    T v{}; bool has = false;
    constexpr Opt() = default;
    constexpr Opt(T x) : v(x), has(true) {}
    constexpr explicit operator bool() const { return has; }
    constexpr const T &operator*() const { return v; }
};
constexpr Opt<int> find(int k) { if (k > 0) return k * 2; return {}; }
template <int K> int get() {
    if constexpr (constexpr Opt<int> o = find(K)) {
        return *o;
    }
    if constexpr (constexpr int z = K + 1) return z;
    return -1;
}
int plain() {
    if constexpr (constexpr auto o = find(4)) return *o;
    else return 0;
}
int main() { return !(get<3>() == 6 && get<0>() == 1 && get<-1>() == -1 && plain() == 8); }
