// [class.copy.ctor]/11, [intro.object]/8: the implicit copy of an empty
// class with a constructor template beside it (libc++'s default_delete)
// copies no byte: as a [[no_unique_address]] member it shares its address
// with the pointer before it (unique_ptr's move constructor, which zeroed
// the pointer's low byte; Stockfish's vector<unique_ptr<Thread>>)
template <class T> struct deleter {
    constexpr deleter() noexcept = default;
    template <class U> deleter(const deleter<U> &) noexcept {}
};
template <class T> T &&forward_it(T &t) { return static_cast<T &&>(t); }
struct owner {
    [[no_unique_address]] int *p;
    [[no_unique_address]] deleter<int> d;
    owner(int *q) : p(q) {}
    owner(owner &&o) : p(o.release()), d(forward_it(o.get_deleter())) {}
    owner(const owner &o) : p(o.p), d(o.d) {}
    deleter<int> &get_deleter() { return d; }
    int *release() { int *t = p; p = nullptr; return t; }
};
int main() {
    alignas(8) int x[4];
    owner a(&x[1]);
    owner b(static_cast<owner &&>(a));
    if (b.p != &x[1] || a.p)
        return 1;
    owner c(b);
    return c.p != &x[1];
}
