/* [temp.inst]/15: exception specifications of a specialization on a class being defined, instantiated when needed (QHash<int, A> in A) */
/* cxx-run-flags: -fexceptions */
#ifdef _WIN32
extern "C" void (*set_terminate(void (*)()) noexcept)();
namespace std { using ::set_terminate; }
#else
namespace std { using terminate_handler = void (*)(); terminate_handler set_terminate(terminate_handler) noexcept; }
#endif
extern "C" int puts(const char *);
extern "C" int fflush(void *);
extern "C" [[noreturn]] void _Exit(int);
template <class T> struct nd { static constexpr bool value = noexcept(static_cast<T *>(nullptr)->~T()); };
template <class K, class V> struct Node { K k; V v; };
template <class N> struct Span { N *p = nullptr; void free() noexcept(nd<N>::value) { delete p; p = nullptr; } void thr() noexcept(sizeof(N) > 0) { throw 1; } int g() noexcept(sizeof(N) > 1000) { return 1; } };
template <class K, class V> struct Hash { Span<Node<K, V>> *s = nullptr; int n = 0; void clear() noexcept(nd<Node<K, V>>::value) { if (s) s->free(); n = 0; } void bad() noexcept(nd<Node<K,V>>::value == false) { throw 2; } ~Hash() { clear(); } };
struct A { int x = 3; Hash<int, A> h; Span<Node<int, A>> sp; };
int main() {
    A a;
    static_assert(noexcept(a.h.clear())); static_assert(noexcept(a.sp.free())); static_assert(!noexcept(a.sp.g())); static_assert(!noexcept(a.h.bad()));
#if __cplusplus >= 201703L
    void (Span<Node<int, A>>::*pm)() noexcept = &Span<Node<int, A>>::free; (a.sp.*pm)();
#endif
    int r = 0; try { a.h.bad(); } catch (int e) { r = e; }
    std::set_terminate([] { puts("terminate"); fflush(nullptr); _Exit(0); });
    if (r != 2) return 1;
    try { a.sp.thr(); } catch (...) { return 2; }
    return 3;
}
