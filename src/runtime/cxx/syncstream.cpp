// What the streams of <syncstream> share: the locks [syncstream.syncbuf.overview]/1.
#include <mutex>
#include <syncstream>

namespace std
{
inline namespace __v1
{

namespace
{
// The lock of a buffer that is written to now.  Each has its own: the buffer may be another syncbuf, whose emit() takes
// the lock of the one below it, and two such chains that share a lock could wait for each other.
struct Lock {
    recursive_mutex mutex;
    const void *buffer;
    unsigned users; // 0: it is for the next buffer that needs one
    Lock *next;
};
mutex locks_mutex;
Lock *locks; // (never more than there were writers at once)

class Hold
{
    Lock *lock_ = nullptr;

  public:
    explicit Hold(const void *buffer)
    {
        {
            const lock_guard all(locks_mutex);
            Lock *free = nullptr;
            for (Lock *l = locks; l; l = l->next)
                if (!l->users)
                    free = l;
                else if (l->buffer == buffer)
                    lock_ = l;
            if (!lock_)
                lock_ = free;
            if (!lock_)
                locks = lock_ = new Lock{{}, nullptr, 0, locks};
            lock_->buffer = buffer;
            ++lock_->users;
        }
        lock_->mutex.lock();
    }
    ~Hold()
    {
        lock_->mutex.unlock();
        const lock_guard all(locks_mutex);
        --lock_->users;
    }
    Hold(const Hold &) = delete;
    Hold &operator=(const Hold &) = delete;
};
} // namespace

template <class Ch, class Tr>
bool __emit_to(basic_streambuf<Ch, Tr> *to, const Ch *s, size_t n, bool flush)
{
    const Hold hold(to);
    const auto size = static_cast<streamsize>(n);
    return (!n || to->sputn(s, size) == size) &&
           (!flush || to->pubsync() != -1);
}
template bool __emit_to(streambuf *, const char *, size_t, bool);
template bool __emit_to(wstreambuf *, const wchar_t *, size_t, bool);

} // namespace __v1
} // namespace std
