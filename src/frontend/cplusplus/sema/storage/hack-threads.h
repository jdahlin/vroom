/* HACK: lowering on threads: one lock for symbols, one for interned types */
#pragma once
#include <atomic>
namespace cplusplus::sema
{
/* 0: the thread that lowers alone; else a worker's number */
extern constinit thread_local int hack_me;
extern constinit thread_local bool hack_refused;
extern bool hack_threaded;
extern int hack_width;
inline constexpr int hack_most = 17;
void hack_lock();
void hack_unlock();
struct HackLock {
    const bool held = hack_threaded;
    HackLock() { if (held) hack_lock(); }
    ~HackLock() { if (held) hack_unlock(); }
    HackLock(const HackLock &) = delete;
    HackLock &operator=(const HackLock &) = delete;
};
extern std::atomic<int> hack_type_word;
struct HackTypeLock {
    const bool held = hack_threaded;
    HackTypeLock()
    {
        if (held)
            while (hack_type_word.exchange(1, std::memory_order_acquire))
                while (hack_type_word.load(std::memory_order_relaxed))
                    __builtin_ia32_pause();
    }
    ~HackTypeLock() { if (held) hack_type_word.store(0, std::memory_order_release); }
    HackTypeLock(const HackTypeLock &) = delete;
    HackTypeLock &operator=(const HackTypeLock &) = delete;
};
} // namespace cplusplus::sema
