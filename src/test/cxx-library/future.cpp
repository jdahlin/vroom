// <future>: promises, futures, tasks and async; atomics of enumerations.
#include <atomic>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

static int failures;
#define CHECK(x) ((x) ? 0 : (++failures, __builtin_printf("%d: %s\n", __LINE__, #x)))

template <class F> static std::future_errc error_of(F f)
{
    try {
        f();
    } catch (const std::future_error &e) {
        return static_cast<std::future_errc>(e.code().value());
    }
    return std::future_errc();
}
struct Counted {
    static inline int alive = 0;
    int v;
    explicit Counted(int x) : v(x) { ++alive; }
    Counted(const Counted &x) : v(x.v) { ++alive; }
    ~Counted() { --alive; }
};
struct Gone {
    std::atomic<bool> *b;
    ~Gone() { b->store(true); }
};
template <class T> struct Mine {
    using value_type = T;
    int *n;
    explicit Mine(int *p) : n(p) {}
    template <class U> Mine(const Mine<U> &x) : n(x.n) {}
    T *allocate(std::size_t k) { ++*n; return static_cast<T *>(::operator new(k * sizeof(T))); }
    void deallocate(T *p, std::size_t) { --*n; ::operator delete(p); }
};
enum class Small : unsigned char { a, b };

int main()
{
    using std::future_errc;
    {
        std::promise<int> p;
        std::future<int> f = p.get_future();
        CHECK(f.wait_for(std::chrono::milliseconds(1)) == std::future_status::timeout);
        CHECK(error_of([&] { p.get_future(); }) == future_errc::future_already_retrieved);
        std::thread t([&] { p.set_value(7); });
        CHECK(f.get() == 7 && !f.valid());
        t.join();
        CHECK(error_of([&] { f.get(); }) == future_errc::no_state);
        CHECK(error_of([&] { p.set_value(8); }) == future_errc::promise_already_satisfied);
    }
    {
        std::future<std::string> f;
        {
            std::promise<std::string> p;
            f = p.get_future();
        }
        CHECK(error_of([&] { f.get(); }) == future_errc::broken_promise);
    }
    {
        int x = 1;
        std::promise<int &> p;
        auto s = p.get_future().share();
        auto s2 = s;
        p.set_value(x);
        CHECK(&s.get() == &x && &s2.get() == &x);
        std::promise<void> q;
        auto f = q.get_future();
        q.set_exception(std::make_exception_ptr(3));
        int caught = 0;
        try {
            f.get();
        } catch (int e) {
            caught = e;
        }
        CHECK(caught == 3);
    }
    {
        std::promise<Counted> p;
        auto f = p.get_future();
        p.set_value(Counted(4));
        CHECK(f.get().v == 4);
        int n = 0;
        {
            std::promise<std::unique_ptr<int>> a(std::allocator_arg, Mine<char>(&n));
            CHECK(n == 1);
            auto g = a.get_future();
            a.set_value(std::make_unique<int>(5));
            CHECK(*g.get() == 5);
        }
        CHECK(n == 0);
    }
    CHECK(Counted::alive == 0);
    {
        std::packaged_task<int(int, std::string)> t([n = 0](int a, std::string s) mutable { return ++n + a + int(s.size()); });
        auto f = t.get_future();
        t(1, "ab");
        CHECK(f.get() == 4);
        CHECK(error_of([&] { t(1, ""); }) == future_errc::promise_already_satisfied);
        t.reset();
        f = t.get_future();
        std::thread(std::move(t), 2, "abc").join();
        CHECK(f.get() == 7 && !t.valid());
        std::packaged_task d([](long v) { return v * 2.0; });
        static_assert(std::is_same_v<decltype(d), std::packaged_task<double(long)>>);
        auto g = d.get_future();
        d(4);
        CHECK(g.get() == 8.0);
    }
    {
        auto a = std::async(std::launch::async, [](int x) { return std::this_thread::get_id() == std::thread::id() ? 0 : x; }, 9);
        auto b = std::async(std::launch::deferred, [] { return std::this_thread::get_id(); });
        auto c = std::async([]() -> int { throw 5; });
        CHECK(b.wait_for(std::chrono::seconds(0)) == std::future_status::deferred);
        CHECK(a.get() == 9 && b.get() == std::this_thread::get_id());
        int caught = 0;
        try {
            c.get();
        } catch (int e) {
            caught = e;
        }
        CHECK(caught == 5);
        std::atomic<int> ran{0};
        {
            auto d = std::async(std::launch::async, [&] { std::this_thread::sleep_for(std::chrono::milliseconds(5)); ++ran; });
        }
        CHECK(ran == 1);
        std::vector<std::future<int>> many;
        for (int i = 0; i < 50; ++i)
            many.push_back(std::async(std::launch::async, [i] { return i; }));
        int sum = 0;
        for (auto &m : many)
            sum += m.get();
        CHECK(sum == 1225);
    }
    for (int i = 0; i < 20; ++i) {
        // ready only when the thread's objects are gone
        std::atomic<bool> gone{false}, at_ready{false};
        std::promise<int> p;
        auto f = p.get_future();
        std::thread t([&, q = std::move(p)]() mutable {
            static thread_local Gone g;
            g.b = &gone;
            q.set_value_at_thread_exit(1);
        });
        f.wait();
        at_ready = gone.load();
        t.join();
        CHECK(at_ready && f.get() == 1);
        std::mutex m;
        std::condition_variable c;
        bool done = false;
        std::thread u([&] {
            std::unique_lock<std::mutex> l(m);
            done = true;
            std::notify_all_at_thread_exit(c, std::move(l));
        });
        std::unique_lock<std::mutex> l(m);
        c.wait(l, [&] { return done; });
        l.unlock();
        u.join();
    }
    std::atomic<Small> e{Small::a};
    e = Small::b;
    Small was = Small::b;
    CHECK(e.compare_exchange_strong(was, Small::a) && e.exchange(Small::b) == Small::a && e == Small::b);
    return failures != 0;
}
