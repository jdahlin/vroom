// <memory_resource>: the global resources, the pools and the monotonic buffer.
#include <memory_resource>
#include <mutex>

namespace std
{
inline namespace __v1
{
namespace pmr
{

memory_resource::~memory_resource() = default;

namespace
{
class NewDelete final : public memory_resource
{
    void *do_allocate(size_t n, size_t align) override
    {
        return align > __STDCPP_DEFAULT_NEW_ALIGNMENT__
                   ? ::operator new(n, static_cast<align_val_t>(align))
                   : ::operator new(n);
    }
    void do_deallocate(void *p, size_t n, size_t align) override
    {
        if (align > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
            ::operator delete(p, n, static_cast<align_val_t>(align));
        else
            ::operator delete(p, n);
    }
    bool do_is_equal(const memory_resource &x) const noexcept override
    {
        return this == &x;
    }
};
class Null final : public memory_resource
{
    void *do_allocate(size_t, size_t) override
    {
        __throw_bad_alloc();
    }
    void do_deallocate(void *, size_t, size_t) override
    {
    }
    bool do_is_equal(const memory_resource &x) const noexcept override
    {
        return this == &x;
    }
};
// (never destroyed: what others' destructors give back may come later)
template <class T> union Lasting {
    T resource;
    constexpr Lasting() : resource()
    {
    }
    ~Lasting()
    {
    }
};
} // namespace
static Lasting<NewDelete> new_delete;
static Lasting<Null> null;
static memory_resource *default_resource = &new_delete.resource;

memory_resource *new_delete_resource() noexcept
{
    return &new_delete.resource;
}
memory_resource *null_memory_resource() noexcept
{
    return &null.resource;
}
memory_resource *set_default_resource(memory_resource *r) noexcept
{
    return __atomic_exchange_n(&default_resource, r ? r : &new_delete.resource,
                               __ATOMIC_ACQ_REL);
}
memory_resource *get_default_resource() noexcept
{
    return __atomic_load_n(&default_resource, __ATOMIC_ACQUIRE);
}

// behind the memory it is about, where the size is known, so that the memory has its alignment
struct __upstream_block {
    __upstream_block *next, *before;
    void *start;
    size_t size, align;
};
static constexpr size_t most = static_cast<size_t>(-1);
static size_t up_to(size_t n, size_t align)
{
    return (n + align - 1) & ~(align - 1);
}
static __upstream_block *block_of(void *p, size_t n)
{
    return reinterpret_cast<__upstream_block *>(
        static_cast<char *>(p) + up_to(n, alignof(__upstream_block)));
}
static void *block_get(memory_resource *up, __upstream_block *&list, size_t n,
                       size_t align)
{
    if (n > most - 2 * sizeof(__upstream_block))
        __throw_bad_alloc();
    if (align < alignof(__upstream_block))
        align = alignof(__upstream_block);
    const size_t size =
        up_to(n, alignof(__upstream_block)) + sizeof(__upstream_block);
    void *const p = up->allocate(size, align);
    list = ::new (static_cast<void *>(block_of(p, n)))
        __upstream_block{list, nullptr, p, size, align};
    if (list->next)
        list->next->before = list;
    return p;
}
static void blocks_release(memory_resource *up, __upstream_block *&list)
{
    while (list) {
        const __upstream_block b = *list;
        list = b.next;
        up->deallocate(b.start, b.size, b.align);
    }
}

// ---- the pools: of blocks of 8 bytes, 16, and so on ----

static constexpr size_t smallest = 8;
static constexpr size_t largest = 1 << 22;

struct unsynchronized_pool_resource::__pool {
    void *free;  // a list through the blocks
    char *fresh; // ... and blocks that were never used
    size_t left; // of those
    size_t next; // blocks in the next chunk
    __upstream_block *chunks;
};
static unsigned pool_of(size_t n)
{
    return n <= smallest ? 0
                         : 61 - static_cast<unsigned>(__builtin_clzll(n - 1));
}
unsynchronized_pool_resource::unsynchronized_pool_resource(
    const pool_options &o, memory_resource *up)
    : __up(up), __o(o)
{
    size_t &block = __o.largest_required_pool_block;
    if (block == 0)
        block = 4096;
    if (block > largest)
        block = largest;
    block = smallest << pool_of(block);
    size_t &blocks = __o.max_blocks_per_chunk;
    if (blocks == 0 || blocks > 1 << 16)
        blocks = 1 << 16;
}
unsynchronized_pool_resource::~unsynchronized_pool_resource()
{
    release();
}
void unsynchronized_pool_resource::release()
{
    blocks_release(__up, __large);
    if (!__pools)
        return;
    const unsigned n = pool_of(__o.largest_required_pool_block) + 1;
    for (unsigned k = 0; k != n; ++k)
        blocks_release(__up, __pools[k].chunks);
    __up->deallocate(__pools, n * sizeof(__pool), alignof(__pool));
    __pools = nullptr;
}
void *unsynchronized_pool_resource::do_allocate(size_t n, size_t align)
{
    // (a block is aligned to its size)
    const size_t size = n > align ? n : align;
    if (size > __o.largest_required_pool_block)
        return block_get(__up, __large, n, align);
    if (!__pools) {
        const unsigned count = pool_of(__o.largest_required_pool_block) + 1;
        __pools = static_cast<__pool *>(
            __up->allocate(count * sizeof(__pool), alignof(__pool)));
        for (unsigned k = 0; k != count; ++k)
            __pools[k] = {nullptr, nullptr, 0, 0, nullptr};
    }
    const unsigned which = pool_of(size);
    __pool &p = __pools[which];
    if (p.free) {
        void *const block = p.free;
        __builtin_memcpy(&p.free, block, sizeof p.free);
        return block;
    }
    const size_t block_size = smallest << which;
    if (!p.left) {
        size_t count = p.next ? p.next : 1024 / block_size;
        if (count < 1)
            count = 1;
        if (count > __o.max_blocks_per_chunk)
            count = __o.max_blocks_per_chunk;
        p.fresh = static_cast<char *>(
            block_get(__up, p.chunks, count * block_size, block_size));
        p.left = count;
        p.next = count * 2;
    }
    void *const block = p.fresh;
    p.fresh += block_size;
    --p.left;
    return block;
}
void unsynchronized_pool_resource::do_deallocate(void *p, size_t n,
                                                 size_t align)
{
    const size_t size = n > align ? n : align;
    if (size > __o.largest_required_pool_block) {
        __upstream_block *const b = block_of(p, n);
        if (b->next)
            b->next->before = b->before;
        (b->before ? b->before->next : __large) = b->next;
        __up->deallocate(b->start, b->size, b->align);
        return;
    }
    __pool &pool = __pools[pool_of(size)];
    __builtin_memcpy(p, &pool.free, sizeof pool.free);
    pool.free = p;
}
bool unsynchronized_pool_resource::do_is_equal(
    const memory_resource &x) const noexcept
{
    return this == &x;
}

static mutex &lock_in(unsigned char *at)
{
    static_assert(sizeof(mutex) <= 40 && alignof(mutex) <= 8);
    return *reinterpret_cast<mutex *>(at);
}
synchronized_pool_resource::synchronized_pool_resource(const pool_options &o,
                                                       memory_resource *up)
    : __r(o, up)
{
    ::new (static_cast<void *>(__lock)) mutex;
}
synchronized_pool_resource::~synchronized_pool_resource()
{
    lock_in(__lock).~mutex();
}
void synchronized_pool_resource::release()
{
    const lock_guard<mutex> l(lock_in(__lock));
    __r.release();
}
void *synchronized_pool_resource::do_allocate(size_t n, size_t align)
{
    const lock_guard<mutex> l(lock_in(__lock));
    return __r.allocate(n, align);
}
void synchronized_pool_resource::do_deallocate(void *p, size_t n, size_t align)
{
    const lock_guard<mutex> l(lock_in(__lock));
    __r.deallocate(p, n, align);
}
bool synchronized_pool_resource::do_is_equal(
    const memory_resource &x) const noexcept
{
    return this == &x;
}

// ---- the monotonic buffer ----

monotonic_buffer_resource::monotonic_buffer_resource(void *p, size_t n,
                                                     memory_resource *up)
    : __up(up), __at(static_cast<char *>(p)), __end(__at + n), __first(p),
      __first_size(n), __first_next(n < 512 ? 1024 : 2 * n),
      __next(__first_next)
{
}
monotonic_buffer_resource::monotonic_buffer_resource(size_t n,
                                                     memory_resource *up)
    : __up(up), __at(nullptr), __end(nullptr), __first(nullptr),
      __first_size(0), __first_next(n ? n : 1), __next(__first_next)
{
}
monotonic_buffer_resource::~monotonic_buffer_resource()
{
    release();
}
void monotonic_buffer_resource::release()
{
    blocks_release(__up, __blocks);
    __at = static_cast<char *>(__first);
    __end = __at + __first_size;
    __next = __first_next;
}
void *monotonic_buffer_resource::do_allocate(size_t n, size_t align)
{
    const size_t skip = -reinterpret_cast<size_t>(__at) & (align - 1);
    const auto left = static_cast<size_t>(__end - __at);
    if (!__at || skip > left || n > left - skip) {
        const size_t size = n > __next ? n : __next;
        __at = static_cast<char *>(block_get(__up, __blocks, size, align));
        __end = __at + size;
        __next = size > most / 4 ? size : 2 * size;
    } else {
        __at += skip;
    }
    void *const p = __at;
    __at += n;
    return p;
}
void monotonic_buffer_resource::do_deallocate(void *, size_t, size_t)
{
}
bool monotonic_buffer_resource::do_is_equal(
    const memory_resource &x) const noexcept
{
    return this == &x;
}

} // namespace pmr
} // namespace __v1
} // namespace std
