/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.unqual]/10: names in the template arguments of a friend's declarator-id are looked up in the class
// granting friendship (WebKit's SharedTimebase and std::make_unique)
extern "C" int printf(const char *, ...);
namespace lib {
template <class T> struct Own { T *p; };
template <class T, class... A> constexpr Own<T> make(A &&...a) { return {new T(static_cast<A &&>(a)...)}; }
template <class T> void make(int) requires(sizeof(T) > 1000);
}
namespace core {
struct Memory { int n; };
class Timebase {
    friend constexpr lib::Own<Timebase> lib::make<Timebase>(Memory &&);
    explicit Timebase(Memory &&m) : n(m.n) {}
public:
    int n;
};
}
int main() { auto t = lib::make<core::Timebase>(core::Memory{6}); printf("%d\n", t.p->n); delete t.p; }
