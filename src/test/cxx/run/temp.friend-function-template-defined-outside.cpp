/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.friend]: a function template a class template befriends, defined outside it: its parameters are
// its own, also where a specialization of the class was made before the definition
extern "C" int printf(const char *, ...);
template <class T, class M = int> class Owner {
public:
    Owner(const Owner &) = delete;
    Owner(Owner &&o) : p(o.p) { o.p = nullptr; }
    ~Owner() { if (p) printf("free %d\n", int(sizeof(M))); }
    template <class U, class O> friend Owner<U, O> adopt(U *);
    T *get() { return p; }
private:
    explicit Owner(T *q) : p(q) {}
    T *p{nullptr};
};
static_assert(sizeof(Owner<int>) == sizeof(int *));
template <class U, class O> Owner<U, O> adopt(U *q) { return Owner<U, O>(q); }
struct W { int n; };
int main() { W w{4}; int i = 3; auto a = adopt<W, char>(&w); auto b = adopt<int, long long>(&i); printf("%d %d\n", a.get()->n, *b.get()); }
