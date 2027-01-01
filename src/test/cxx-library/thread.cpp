#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...) ((__VA_ARGS__) ? 0 : (bad++, printf("%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__)))
using namespace std::chrono_literals; namespace ch = std::chrono;
struct P { int a; char b; bool operator==(const P &o) const { return a == o.a && b == o.b; } };
static_assert(ch::duration_cast<ch::seconds>(1500ms) == 1s && 1h == 60min && 1s + 1ms == 1001ms && ch::duration<double>(1ms).count() == 0.001 && 90s / 1min == 1 && ch::floor<ch::seconds>(-1ms) == -1s && ch::ceil<ch::seconds>(1ms) == 1s && ch::round<ch::seconds>(1500ms) == 2s && 3 * 2s == 6s && -(1s) < 0s && 7s % 4s == 3s && 1.5s > 1s);
static_assert(std::is_same_v<std::common_type_t<ch::seconds, ch::milliseconds>, ch::milliseconds> && !std::is_convertible_v<ch::milliseconds, ch::seconds> && std::is_convertible_v<ch::seconds, ch::duration<float>> && std::ratio_add<std::ratio<1, 3>, std::ratio<1, 6>>::den == 2 && std::ratio_less_v<std::milli, std::ratio<1>>);
std::atomic<int> g{5};
std::mutex gm;
int main() {
    std::atomic<int> i{1}; CHECK(i++ == 1 && ++i == 3 && (i += 4) == 7 && i.fetch_sub(2) == 7 && i == 5 && (i |= 8) == 13 && i.exchange(2) == 13); int e = 3; CHECK(!i.compare_exchange_strong(e, 9) && e == 2 && i.compare_exchange_strong(e, 9) && i.load(std::memory_order_acquire) == 9 && i.is_lock_free()); i = 4; CHECK(std::atomic_fetch_add(&i, 1) == 4 && std::atomic_load(&i) == 5); int arr[4]; std::atomic<int *> p(arr); p += 2; CHECK(p++ == arr + 2 && p.load() == arr + 3); std::atomic<P> s(P{1, 'a'}); CHECK(s.load() == P{1, 'a'} && s.exchange({2, 'b'}) == P{1, 'a'}); std::atomic<bool> b(false); b = true; CHECK(b && !std::atomic<short>(0)); std::atomic_flag f = ATOMIC_FLAG_INIT; CHECK(!f.test_and_set() && f.test_and_set()); static_assert(std::atomic<long>::is_always_lock_free && sizeof(std::atomic<P>) == 8 && alignof(std::atomic<P>) == 8);
    { std::mutex m; std::recursive_mutex rm; std::shared_mutex sm; std::condition_variable cv; long count = 0, rc = 0, sc = 0; bool go = false; std::atomic<int> reads{0}; std::vector<std::thread> ts;
      for (int t = 0; t < 8; t++) ts.emplace_back([&, t] { { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return go; }); } for (int k = 0; k < 20000; k++) { { std::lock_guard<std::mutex> l(m); count++; } if (k % 8 == 0) { std::scoped_lock l(rm); std::scoped_lock l2(rm); rc++; } if ((k + t) % 16 == 0) { std::unique_lock l(sm); sc++; } else if (k % 4 == 0) { std::shared_lock l(sm); reads += sc >= 0; } } });
      std::this_thread::sleep_for(5ms); { std::lock_guard l(m); go = true; } cv.notify_all(); for (auto &t : ts) t.join(); CHECK(count == 160000 && rc == 20000 && sc == 10000 && reads > 0); }
    { std::mutex m; std::condition_variable cv, back; int turn = 0; std::thread t([&] { for (int k = 0; k < 2000; k++) { std::unique_lock l(m); cv.wait(l, [&] { return turn == 1; }); turn = 0; back.notify_one(); } }); for (int k = 0; k < 2000; k++) { std::unique_lock l(m); turn = 1; cv.notify_one(); back.wait(l, [&] { return turn == 0; }); } t.join(); std::unique_lock l(m); auto t0 = ch::steady_clock::now(); CHECK(cv.wait_for(l, 10ms) == std::cv_status::timeout && ch::steady_clock::now() - t0 >= 10ms); CHECK(!cv.wait_until(l, ch::system_clock::now() + 5ms, [] { return false; }) && l.owns_lock()); }
    { std::timed_mutex m; m.lock(); std::thread([&] { CHECK(!m.try_lock() && !m.try_lock_for(5ms)); }).join(); m.unlock(); CHECK(m.try_lock_for(1ms)); m.unlock(); std::shared_timed_mutex s; s.lock_shared(); std::thread([&] { CHECK(s.try_lock_shared_for(1ms)); s.unlock_shared(); CHECK(!s.try_lock_for(3ms)); }).join(); s.unlock_shared(); s.lock(); s.unlock(); CHECK(s.try_lock()); s.unlock(); }
    { std::once_flag o; int n = 0; try { std::call_once(o, [&] { n++; throw 1; }); } catch (int) {} std::vector<std::thread> ts; for (int t = 0; t < 4; t++) ts.emplace_back([&] { std::call_once(o, [&](int k) { std::this_thread::sleep_for(1ms); n += k; }, 10); CHECK(n == 11); }); for (auto &t : ts) t.join(); CHECK(n == 11); }
    { std::mutex a, c, d; std::vector<std::thread> ts; int n = 0; for (int t = 0; t < 4; t++) ts.emplace_back([&, t] { for (int k = 0; k < 2000; k++) { if (t % 2) { std::scoped_lock l(a, c, d); n++; } else { std::scoped_lock l(d, a, c); n++; } } }); for (auto &t : ts) t.join(); CHECK(n == 8000); CHECK(std::try_lock(a, c) == -1); std::unique_lock l(a, std::adopt_lock), l2(c, std::adopt_lock); CHECK(std::try_lock(d, a) == 1 && d.try_lock()); d.unlock(); try { l.lock(); CHECK(false); } catch (const std::system_error &e) { CHECK(e.code() == std::errc::resource_deadlock_would_occur); } }
    { std::condition_variable_any cv; std::shared_mutex m; bool go = false; std::thread t([&] { std::shared_lock l(m); cv.wait(l, [&] { return go; }); }); { std::unique_lock l(m); go = true; } cv.notify_all(); t.join(); }
    std::string str = "x"; int out = 0; std::thread t([](std::string s, int &o, std::unique_ptr<int> u) { o = int(s.size()) + *u; }, str, std::ref(out), std::make_unique<int>(4)); CHECK(t.joinable() && t.get_id() != std::this_thread::get_id()); std::thread t2 = std::move(t); t2.join(); CHECK(out == 5 && !t2.joinable() && std::thread::hardware_concurrency() > 0); try { t2.join(); CHECK(false); } catch (const std::system_error &) {}
    std::error_code ec(ENOENT, std::system_category()); CHECK(ec == std::errc::no_such_file_or_directory && ec && ec.message() == "No such file or directory" && std::make_error_code(std::errc::invalid_argument).value() == EINVAL && ec != std::errc::io_error && !std::error_code()); CHECK(std::string(std::system_error(ec, "open").what()) == "open: No such file or directory"); CHECK(ch::system_clock::to_time_t(ch::system_clock::now()) > 1700000000 && ch::system_clock::from_time_t(5).time_since_epoch() == 5s);
#if __cplusplus >= 202002L
    { std::atomic<int> w{0}; std::atomic<char> c{0}; std::thread t([&] { w.wait(0); CHECK(w == 1); c = 1; c.notify_one(); }); w = 1; w.notify_all(); c.wait(0); CHECK(c == 1); t.join(); std::atomic<double> d{1}; d += 2.5; CHECK(d == 3.5); CHECK((1s <=> 1000ms) == 0); }
#endif
    return bad;
}
