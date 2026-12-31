/*
 * library-memory.h: where the containers and pools of the front end have their
 * memory: the heap, or while the library is read into an image
 * (library-image.h) the image's range of addresses.
 */
#ifndef VCC_FRONTEND_RUST_LIBRARY_MEMORY_H
#define VCC_FRONTEND_RUST_LIBRARY_MEMORY_H

namespace rust
{

/* what the image has given out.  A block has its size in the 16 bytes before
   it, and is reused for one of the same size: a parser's arrays come and go */
class ImageRegion
{
  public:
    /* the same in every process, as pointers into it are written to a file: far
       from where Linux puts programs, their heaps, libraries and stacks */
    static constexpr uintptr_t base = uintptr_t{0x2000} << 32;
    static constexpr size_t capacity = size_t{8} << 30;

    static bool has(const void *p)
    {
        return std::bit_cast<uintptr_t>(p) - base < capacity;
    }
    /* the range has been mapped: it is used from `first` bytes on */
    void open(size_t first);
    void *allocate(size_t bytes);
    void release(void *p);
    static size_t size_of(void *p);
    size_t size() const
    {
        return taken.used;
    }

  private:
    static constexpr size_t unit = 16; /* that all is aligned to */
    static constexpr size_t least_split = size_t{64} << 10;
    static size_t &size_before(void *p);
    void *split(size_t bytes);
    void *&free_of(size_t size)
    {
        return free[static_cast<size_t>(std::bit_width(size))];
    }

    common::Region taken{};
    /* by the logarithm of their size, each with the next one in it */
    std::array<void *, 64> free{};
};

/* the one that this thread reads the library into, or null */
extern constinit thread_local ImageRegion *image_region;

/* allocator.h's interface.  An array of the image that a program lets grow
   moves to the heap */
class NodeMemory
{
  public:
    static void *allocate(size_t bytes)
    {
        if (image_region) [[unlikely]]
            return image_region->allocate(bytes);
        return common::HeapAllocator::allocate(bytes);
    }
    static void *allocate_zeroed(size_t bytes)
    {
        if (image_region) [[unlikely]]
            return memset(image_region->allocate(bytes), 0, bytes);
        return common::HeapAllocator::allocate_zeroed(bytes);
    }
    static void *reallocate(void *p, size_t bytes)
    {
        if (image_region || ImageRegion::has(p)) [[unlikely]]
            return move(p, bytes);
        return common::HeapAllocator::reallocate(p, bytes);
    }
    static void release(void *p)
    {
        if (!ImageRegion::has(p)) [[likely]]
            common::HeapAllocator::release(p);
        else if (image_region)
            image_region->release(p);
    }

  private:
    static void *move(void *p, size_t bytes);
};

template <typename T>
using OwnedArray = common::Owned<common::vector<T, NodeMemory>>;
template <typename Key, typename Value>
using OwnedMap =
    common::Owned<common::unordered_map<Key, Value, common::hash<Key>,
                                        common::equal_to<Key>, NodeMemory>>;
template <typename Key>
using OwnedSet =
    common::Owned<common::unordered_set<Key, common::hash<Key>,
                                        common::equal_to<Key>, NodeMemory>>;

} // namespace rust
#endif
