/* [over.match.class.deduct]/1: deduction from a constructor whose parameters depend on traits */
extern "C" int printf(const char*,...);
template <class T> T&& declval();
struct Mutex { void lock(){} void unlock(){} };
template <class M> class Locker {
    static constexpr bool ok = noexcept(declval<M>().lock());
    M *m;
public:
    [[nodiscard]] inline explicit Locker(M *x) noexcept(ok) : m(x) {}
    [[nodiscard]] inline Locker(Locker &&o) noexcept : m(o.m) { o.m = nullptr; }
    ~Locker() {}
    M *mutex() const { return m; }
};
Mutex x; const Mutex cx{};
int main() {
    Locker l(&x);
    const Locker k(&x);
    auto e = Locker{&x};
    printf("%d %d\n", l.mutex() == &x, k.mutex() == e.mutex());
}
