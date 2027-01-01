// C++20's threads: <stop_token>, jthread, <semaphore>, <latch>, <barrier>, atomic_ref
#if __cplusplus >= 202002L
#include <assert.h>
#include <atomic>
#include <barrier>
#include <condition_variable>
#include <latch>
#include <mutex>
#include <optional>
#include <semaphore>
#include <stop_token>
#include <thread>
#include <vector>

// a callback that ends its own object, and one that another thread waits for
static void callbacks()
{
    std::stop_source source;
    struct Ends {
        std::optional<std::stop_callback<Ends>> *self;
        int *calls;
        void operator()() const
        {
            ++*calls;
            self->reset();
        }
    };
    int calls = 0;
    std::optional<std::stop_callback<Ends>> ends;
    ends.emplace(source.get_token(), Ends{&ends, &calls});
    bool done = false;
    std::atomic<bool> began = false;
    auto slow = [&] {
        began = true;
        began.notify_one();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        done = true;
    };
    std::optional<std::stop_callback<decltype(slow)>> waited;
    waited.emplace(source.get_token(), slow);
    std::jthread asks([&] { assert(source.request_stop()); });
    began.wait(false);
    waited.reset();
    assert(done);
    asks.join();
    assert(calls == 1 && !ends && !source.request_stop());
    std::stop_callback late(source.get_token(), [&] { ++calls; });
    assert(calls == 2);
}

int main()
{
    callbacks();
    {
        std::mutex m;
        std::condition_variable_any c;
        bool held = true;
        {
            std::jthread t([&](std::stop_token stop) {
                std::unique_lock lock(m);
                held = c.wait(lock, stop, [] { return false; });
            });
        } // (asks it to stop, and joins it)
        assert(!held);
    }
    {
        std::counting_semaphore<4> slots(2);
        std::latch ready(4);
        std::atomic<int> in = 0, most = 0;
        std::vector<std::jthread> threads;
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([&] {
                ready.arrive_and_wait();
                for (int k = 0; k < 2000; ++k) {
                    slots.acquire();
                    const int n = ++in;
                    int seen = most;
                    while (n > seen && !most.compare_exchange_weak(seen, n)) {
                    }
                    --in;
                    slots.release();
                }
            });
        threads.clear();
        assert(most >= 1 && most <= 2);
        assert(slots.try_acquire() && slots.try_acquire());
        assert(!slots.try_acquire_for(std::chrono::milliseconds(1)));
    }
    {
        int phases = 0, sum = 0;
        std::barrier sync(3, [&]() noexcept { ++phases; });
        std::vector<std::jthread> threads;
        for (int i = 0; i < 3; ++i)
            threads.emplace_back([&, i] {
                for (int k = 0; k < 500; ++k) {
                    std::atomic_ref(sum) += i;
                    sync.arrive_and_wait();
                }
                sync.arrive_and_drop();
            });
        threads.clear();
        assert(phases == 501 && sum == 1500);
    }
    return 0;
}
#else
int main()
{
    return 0;
}
#endif
