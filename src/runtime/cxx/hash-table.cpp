// The list and the buckets of the unordered containers [unord.req].
#include <unordered_map>

namespace std
{
inline namespace __v1
{

static __hash_node *node(__hash_link *link)
{
    return static_cast<__hash_node *>(link);
}

// puts n after the one that is the same, or first in its bucket
void __hash_head::__insert(__hash_node *n, __hash_node *after) noexcept
{
    ++__n;
    __hash_link **bucket = &__buckets[__bucket_of(n->__hash, __shift)];
    __hash_link *before = after ? after : *bucket;
    if (!before) {
        before = *bucket = this;
        if (__next)
            __buckets[__bucket_of(node(__next)->__hash, __shift)] = n;
    }
    n->__next = before->__next;
    before->__next = n;
    // (the last of a bucket has the link to the next one)
    if (after && n->__next) {
        __hash_link **next =
            &__buckets[__bucket_of(node(n->__next)->__hash, __shift)];
        if (next != bucket)
            *next = n;
    }
}

void __hash_head::__remove(__hash_node *n) noexcept
{
    --__n;
    __hash_link *before = __before(n);
    __hash_link **bucket = &__buckets[__bucket_of(n->__hash, __shift)];
    __hash_link **next_bucket = nullptr;
    if (n->__next)
        next_bucket = &__buckets[__bucket_of(node(n->__next)->__hash, __shift)];
    if (next_bucket != bucket) {
        // n is the last of its bucket
        if (next_bucket)
            *next_bucket = before;
        if (*bucket == before)
            *bucket = nullptr;
    }
    before->__next = n->__next;
}

void __hash_head::__take(__hash_head &from) noexcept
{
    *this = from;
    if (__next)
        __buckets[__bucket_of(node(__next)->__hash, __shift)] = this;
    from = __hash_head();
    from.__load = __load;
}

void __hash_head::__clear() noexcept
{
    __next = nullptr;
    __n = 0;
    if (__buckets)
        __builtin_memset(__buckets, 0, __count() * sizeof *__buckets);
}

void __hash_head::__free() noexcept
{
    for (__hash_link *link = __next; link;) {
        __hash_link *next = link->__next;
        ::operator delete(static_cast<void *>(link));
        link = next;
    }
}

unsigned __hash_head::__shift_for(size_t count) const noexcept
{
    unsigned bits = 3;
    while (bits < 59 && size_t(1) << bits < count)
        ++bits;
    return 64 - bits;
}

size_t __hash_head::__needed(size_t elements) const noexcept
{
    if (__load == 1)
        return elements;
    const float count = static_cast<float>(elements) / __load;
    size_t whole = static_cast<size_t>(count);
    return static_cast<float>(whole) < count ? whole + 1 : whole;
}

void __hash_head::__use(__hash_link **buckets, unsigned shift) noexcept
{
    __buckets = buckets;
    __shift = shift;
    __limit = __load == 1
                  ? __count()
                  : static_cast<size_t>(static_cast<float>(__count()) * __load);
    __hash_link *link = __next;
    __next = nullptr;
    __n = 0;
    __hash_node *last = nullptr;
    while (link) {
        __hash_node *n = node(link);
        link = link->__next;
        // (those that are the same have one hash, and stay together)
        __insert(n, last && last->__hash == n->__hash ? last : nullptr);
        last = n;
    }
}

void __hash_head::__rehash(size_t count)
{
    const unsigned shift = __shift_for(count);
    const size_t size = (size_t(1) << (64 - shift)) * sizeof(__hash_link *);
    auto **buckets = static_cast<__hash_link **>(::operator new(size));
    __builtin_memset(buckets, 0, size);
    ::operator delete(static_cast<void *>(__buckets));
    __use(buckets, shift);
}

} // namespace __v1
} // namespace std
