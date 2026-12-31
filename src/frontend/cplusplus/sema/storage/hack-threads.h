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
/* analysing on threads (hack_threaded too): the segment of the tables that this
   one appends to, 0 for their end */
extern bool hack_sema;
extern constinit thread_local int hack_segment;
[[noreturn]] void hack_give_up(const char *why);
/* the classes that are whole: made before the threads, or by one of them that
   has let go of it */
extern unsigned char *hack_settled;
inline constexpr int hack_most = 17;
/* What one thread makes and others may ask for is its own meanwhile: they wait
   for it.  Where waiting would close a circle, each waiting for the next, it is
   the recursion it would be on one thread, and the state says so. */
enum class HackKind : uint8_t { Class = 1, Function, Variable, Exception, Member, Pattern, FunctionKey, VariableKey, ClassKey, Constraint, Enumeration };
bool hack_own(uint64_t key);
void hack_disown_last();
/* until no other thread has it; false: a recursion */
bool hack_wait(uint64_t key);
inline uint64_t hack_key(HackKind kind, uint32_t index) { return static_cast<uint64_t>(kind) << 32 | index; }
struct HackOwned {
    const bool mine;
    HackOwned(HackKind kind, uint32_t index) : mine(hack_sema && hack_own(hack_key(kind, index))) {}
    ~HackOwned() { if (mine) hack_disown_last(); }
    HackOwned(const HackOwned &) = delete;
    HackOwned &operator=(const HackOwned &) = delete;
};
void hack_lock(int site = 0);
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
    const int segment = hack_segment;
    HackTypeLock()
    {
        hack_segment = 0;
        if (held)
            while (hack_type_word.exchange(1, std::memory_order_acquire))
                while (hack_type_word.load(std::memory_order_relaxed))
                    __builtin_ia32_pause();
    }
    ~HackTypeLock() { hack_segment = segment; if (held) hack_type_word.store(0, std::memory_order_release); }
    HackTypeLock(const HackTypeLock &) = delete;
    HackTypeLock &operator=(const HackTypeLock &) = delete;
};
/* what every body may ask for is made by one thread at a time */
struct HackShare {
    const bool held;
    explicit HackShare(int site, bool wanted = true) : held(hack_sema && wanted) { if (held) hack_lock(site); }
    ~HackShare() { if (held) hack_unlock(); }
    HackShare(const HackShare &) = delete;
    HackShare &operator=(const HackShare &) = delete;
};
} // namespace cplusplus::sema
