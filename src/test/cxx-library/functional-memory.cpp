#include <functional>
#include <memory>
#include <string>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
int alive;
struct A { int v; A(int v = 0) : v(v) { alive++; } A(const A &o) : v(o.v) { alive++; } virtual ~A() { alive--; } int get(int k) const { return v + k; } };
struct B : A, std::enable_shared_from_this<B> { using A::A; };
struct Inc; struct Holder { std::unique_ptr<Inc> p; Holder(); ~Holder(); }; struct Inc { int x = 3; }; Holder::Holder() : p(new Inc) {} Holder::~Holder() {}
struct Del { int *n; void operator()(int *p) { ++*n; delete p; } };
template <class T> struct Al { using value_type = T; int *n; Al(int *n) : n(n) {} template <class U> Al(const Al<U> &o) : n(o.n) {} T *allocate(std::size_t k) { ++*n; return std::allocator<T>().allocate(k); } void deallocate(T *p, std::size_t k) { --*n; std::allocator<T>().deallocate(p, k); } };
int twice(int x) { return 2 * x; }
int main() {
    { std::unique_ptr<A> a(new A(1)), b = std::make_unique<B>(2); CHECK(a->v == 1 && (*b).v == 2); a = std::move(b); CHECK(!b && a->v == 2 && alive == 1); a.reset(); CHECK(a == nullptr && alive == 0);
      auto arr = std::make_unique<A[]>(5); CHECK(alive == 5); arr[2].v = 7; CHECK(arr[2].v == 7); static_assert(!std::is_convertible_v<std::unique_ptr<B[]>, std::unique_ptr<A[]>> && std::is_convertible_v<std::unique_ptr<A[]>, std::unique_ptr<const A[]>> && sizeof(a) == 8 && !std::is_copy_constructible_v<std::unique_ptr<A>>); }
    CHECK(alive == 0); { Holder h; CHECK(h.p->x == 3); } int n = 0; { std::unique_ptr<int, Del> p(new int, Del{&n}); } CHECK(n == 1);
    { std::shared_ptr<A> a = std::make_shared<B>(4), b = a; std::weak_ptr<A> w = a; CHECK(a.use_count() == 2 && a->v == 4 && !w.expired()); auto s = std::dynamic_pointer_cast<B>(a)->shared_from_this(); CHECK(a.use_count() == 3 && s == a); a.reset(); b.reset(); CHECK(alive == 1 && w.lock()); s = nullptr; CHECK(alive == 0 && w.expired() && !w.lock()); try { std::shared_ptr<A> x(w); CHECK(false); } catch (const std::bad_weak_ptr &) {} }
    { std::shared_ptr<B> p(new B(1)); CHECK(p->shared_from_this() == p); std::shared_ptr<int> m(p, &p->v); CHECK(*m == 1 && p.use_count() == 2); std::shared_ptr<void> v = p; CHECK(v); std::shared_ptr<const A> c = p; c = std::make_unique<A>(3); CHECK(c->v == 3); }
    CHECK(alive == 0); n = 0; { std::shared_ptr<int> p(new int(3), Del{&n}); CHECK(std::get_deleter<Del>(p)->n == &n && !std::get_deleter<int>(p)); auto q = p; } CHECK(n == 1);
    n = 0; { auto p = std::allocate_shared<A>(Al<int>(&n), 5); CHECK(n == 1 && p->v == 5); std::shared_ptr<A> q(new A, std::default_delete<A>(), Al<char>(&n)); CHECK(n == 2); } CHECK(n == 0 && alive == 0);
    { std::shared_ptr<A[]> p(new A[3]); p[1].v = 2; CHECK(alive == 3); } CHECK(alive == 0); std::vector<std::shared_ptr<A>> vs; for (int i = 0; i < 100; i++) vs.push_back(std::make_shared<A>(i)); CHECK(alive == 100 && vs[99]->v == 99); vs.clear(); CHECK(alive == 0);
    std::function<int(int)> f; CHECK(!f); try { f(1); CHECK(false); } catch (const std::bad_function_call &) {} f = twice; CHECK(f(4) == 8); int k = 3; f = [&](int x) { return x + k; }; CHECK(f(1) == 4); std::string big(50, 'a'); f = [big](int x) { return int(big.size()) + x; }; auto g = f; CHECK(g(1) == 51 && f(2) == 52); g = std::move(f); CHECK(!f && g(0) == 50); g = nullptr; CHECK(g == nullptr);
    { A a(1); f = [a](int x) { return a.v + x; }; g = f; CHECK(alive == 3); } CHECK(alive == 2); f = g = nullptr; CHECK(alive == 0); std::function<int(const A &, int)> mf = &A::get; { A a(5); CHECK(mf(a, 2) == 7 && std::mem_fn(&A::v)(a) == 5); } f = twice; CHECK(*f.target<int (*)(int)>() == twice && f.target_type() == typeid(int (*)(int)));
    std::function fd = [](int a, double b) { return a + b; }; static_assert(std::is_same_v<decltype(fd), std::function<double(int, double)>>); std::function<void()> vf = [] { return 3; }; vf(); std::function<std::function<int()>(int)> ff = [](int x) { return [x] { return x; }; }; CHECK(ff(9)() == 9);
    using namespace std::placeholders; auto bd = std::bind(twice, _1); CHECK(bd(5) == 10); auto be = std::bind(&A::get, _2, _1); { A a(1); CHECK(be(2, a) == 3); int z = 1; auto r = std::bind([](int &q, int w) { return q += w; }, std::ref(z), std::bind(twice, _1)); CHECK(r(2) == 5 && z == 5); CHECK(std::bind<long>(twice, 4)() == 8); }
    CHECK(std::not_fn([](int x) { return x == 1; })(2) && std::invoke(&A::v, A(3)) == 3 && std::plus<>()(1, 2.5) == 3.5 && std::greater<int>()(2, 1)); int x1 = 1; auto rw = std::ref(x1); rw.get()++; int &rr = rw; CHECK(rr == 2); CHECK(std::make_pair(1, rw).second == 2);
#if __cplusplus >= 202002L
    CHECK(std::bind_front(&A::get, A(1))(2) == 3); auto sa = std::make_shared<A[]>(4, A(2)); CHECK(alive == 4 && sa[3].v == 2);
    sa = nullptr; const auto sub = std::bind_front(std::minus<>(), 10); CHECK(sub(3) == 7);
#endif
#if __cplusplus > 202002L
    CHECK(std::bind_back(std::minus<>(), 10)(3) == -7);
#endif
    CHECK(alive == 0);
    return bad;
}
