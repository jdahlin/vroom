/* port/thread.h with no C++ library:
   clang -x c++ -std=gnu++20 -fno-exceptions -fno-rtti -nostdinc++ -Isrc/include
   src/test/port/thread-test.cpp -o t -pthread   (the C driver links) */
#include <array>
#include <atomic>
#include <stdio.h>

#include "port/thread.h"

namespace
{
std::atomic<int> counted_destructions;
struct MoveOnly {
    int v;
    bool owner = true;
    explicit MoveOnly(int v) : v(v) {}
    MoveOnly(MoveOnly &&o) noexcept : v(o.v) { o.owner = false; }
    MoveOnly(const MoveOnly &) = delete;
    ~MoveOnly()
    {
        if (owner)
            counted_destructions.fetch_add(1, std::memory_order_relaxed);
    }
};

void add(std::atomic<int> *to, int n)
{
    to->fetch_add(n, std::memory_order_relaxed);
}
} // namespace

int main()
{
    std::atomic<int> sum = 0;
    int bad = 0;
    std::array<port::OwnedThread, 8> t;
    for (int i = 0; i < 8; i++)
        t[static_cast<size_t>(i)] = port::OwnedThread(add, &sum, i);
    for (port::OwnedThread &x : t)
        x.join();
    bad |= sum != 28;
    {
        port::OwnedThread m([&sum](MoveOnly a) { sum += a.v; }, MoveOnly(14));
        port::OwnedThread n(static_cast<port::OwnedThread &&>(m));
        bad |= static_cast<int>(m.joinable() || !n.joinable());
        n.join();
        bad |= static_cast<int>(n.joinable());
    }
    bad |= sum != 42 || counted_destructions != 1;
    bad |= port::OwnedThread::hardware_concurrency() == 0;
    if (bad)
        printf("FAIL: sum %d, destructions %d\n", sum.load(),
               counted_destructions.load());
    else
        printf("ok\n");
    return bad;
}
