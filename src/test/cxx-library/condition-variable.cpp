// A notification lets go one thread, and a condition_variable can be destroyed once all are notified.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
extern "C" int printf(const char *, ...);
int bad;
#define CHECK(...)                                                             \
    ((__VA_ARGS__) ? 0 : (bad++, printf("line %d: %s\n", __LINE__, #__VA_ARGS__)))
using namespace std::chrono_literals;

// of three that wait, notify_one() wakes one (#2392)
static void one_for_each()
{
    constexpr int Rounds = 20000;
    std::mutex m;
    std::condition_variable c;
    int waiting = 0, woken = 0;
    bool is_over = false;
    std::vector<std::thread> threads;
    for (int t = 0; t < 3; t++)
        threads.emplace_back([&] {
            std::unique_lock<std::mutex> l(m);
            while (!is_over) {
                waiting++;
                c.wait(l);
                waiting--;
                woken++;
            }
        });
    bool is_one = true;
    for (int sent = 0; sent < Rounds;) {
        std::unique_lock<std::mutex> l(m);
        is_one = is_one && woken <= sent;
        if (waiting == 3 && woken == sent) {
            c.notify_one();
            sent++;
        } else if (!is_one) {
            break;
        } else {
            l.unlock();
            std::this_thread::yield();
        }
    }
    CHECK(is_one);
    {
        std::lock_guard<std::mutex> l(m);
        is_over = true;
        c.notify_all();
    }
    for (std::thread &t : threads)
        t.join();
}

// those that wait for a time and those that are notified, at the same time
static void times()
{
    std::mutex m;
    std::condition_variable c;
    int tokens = 0, taken = 0;
    bool is_over = false;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; t++)
        threads.emplace_back([&, t] {
            std::unique_lock<std::mutex> l(m);
            while (!is_over || tokens) {
                if (t % 2)
                    c.wait(l, [&] { return tokens || is_over; });
                else
                    c.wait_for(l, 20us, [&] { return tokens || is_over; });
                if (tokens) {
                    tokens--;
                    taken++;
                }
            }
        });
    for (int i = 0; i < 20000; i++) {
        {
            std::lock_guard<std::mutex> l(m);
            tokens++;
        }
        c.notify_one();
    }
    {
        std::lock_guard<std::mutex> l(m);
        is_over = true;
    }
    c.notify_all();
    for (std::thread &t : threads)
        t.join();
    CHECK(taken == 20000);

    std::unique_lock<std::mutex> l(m);
    const auto start = std::chrono::steady_clock::now();
    CHECK(c.wait_for(l, 3ms) == std::cv_status::timeout);
    CHECK(std::chrono::steady_clock::now() - start >= 3ms);
    CHECK(c.wait_for(l, -1s) == std::cv_status::timeout && l.owns_lock());
}

// [thread.condition.condvar]/5: destroyed while those notified still return
static void destroyed()
{
    std::mutex m;
    for (int i = 0; i < 300; i++) {
        auto c = std::make_unique<std::condition_variable>();
        int waiting = 0;
        bool go = false;
        std::vector<std::thread> threads;
        for (int t = 0; t < 3; t++)
            threads.emplace_back([&, t] {
                std::unique_lock<std::mutex> l(m);
                waiting++;
                if (t == 0)
                    c->wait_for(l, 30us);
                else
                    c->wait(l);
                CHECK(t == 0 || go);
            });
        for (bool all = false; !all;) {
            std::lock_guard<std::mutex> l(m);
            all = waiting == 3;
        }
        {
            std::lock_guard<std::mutex> l(m);
            go = true;
            c->notify_all();
        }
        __builtin_memset(static_cast<void *>(c.get()), 0xa5, sizeof *c);
        c.reset();
        for (std::thread &t : threads)
            t.join();
    }
}

int main()
{
    one_for_each();
    times();
    destroyed();
    return bad;
}
