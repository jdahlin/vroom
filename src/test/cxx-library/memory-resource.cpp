// <memory_resource> [mem.res], <scoped_allocator> [allocator.adaptor], tuple with an allocator [tuple.cnstr]
#include <assert.h>
#include <atomic>
#include <functional>
#include <map>
#include <memory_resource>
#include <scoped_allocator>
#include <stdint.h>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace pmr = std::pmr;

struct Counting : pmr::memory_resource {
    long bytes = 0;
    int calls = 0;
    void *do_allocate(size_t n, size_t align) override
    {
        bytes += static_cast<long>(n);
        ++calls;
        void *const p = pmr::new_delete_resource()->allocate(n, align);
        assert(reinterpret_cast<uintptr_t>(p) % align == 0);
        return p;
    }
    void do_deallocate(void *p, size_t n, size_t align) override
    {
        bytes -= static_cast<long>(n);
        pmr::new_delete_resource()->deallocate(p, n, align);
    }
    bool do_is_equal(const pmr::memory_resource &x) const noexcept override
    {
        return this == &x;
    }
};

template <class Pool> static void pool()
{
    Counting up;
    {
        Pool r(&up);
        void *p[300];
        for (size_t i = 0; i != 300; ++i) {
            const size_t n = i * i / 7 + 1, align = size_t(1) << i % 8;
            p[i] = r.allocate(n, align);
            assert(reinterpret_cast<uintptr_t>(p[i]) % align == 0);
            __builtin_memset(p[i], 1, n);
        }
        for (size_t i = 0; i != 300; i += 2)
            r.deallocate(p[i], i * i / 7 + 1, size_t(1) << i % 8);
        void *const q = r.allocate(100);
        r.deallocate(q, 100);
        assert(r.allocate(100) == q && r.is_equal(r));
        assert(r.upstream_resource() == &up &&
               r.options().largest_required_pool_block >= 4096);
        r.release();
        assert(up.bytes == 0);
        pmr::vector<pmr::string> v(&r);
        for (int i = 0; i != 100; ++i)
            v.emplace_back("a string that is too long for the object itself");
        assert(v[9].get_allocator().resource() == &r);
    }
    assert(up.bytes == 0);
}

int main()
{
    pool<pmr::unsynchronized_pool_resource>();
    pool<pmr::synchronized_pool_resource>();
    Counting up;
    {
        char here[256];
        pmr::monotonic_buffer_resource r(here, sizeof here, &up);
        char *const p = static_cast<char *>(r.allocate(10, 1));
        assert(p == here && r.allocate(8, 8) != p && up.calls == 0);
        for (int i = 0; i != 1000; ++i)
            assert(reinterpret_cast<uintptr_t>(r.allocate(33, 64)) % 64 == 0);
        assert(up.calls > 0 && up.calls < 20);
        r.release();
        assert(up.bytes == 0 && r.allocate(1, 1) == here);
    }
    assert(up.bytes == 0);

    // the allocator goes on to what a container holds, pairs' members too
    {
        pmr::map<pmr::string, pmr::vector<pmr::string>> m(&up);
        m["a key that is longer than what fits"].emplace_back(
            "and a value that does not fit either");
        m.emplace("b", 3);
        assert(m.size() == 2 && m["b"].size() == 3);
        assert(m.begin()->first.get_allocator().resource() == &up &&
               m.begin()->second[0].get_allocator().resource() == &up);
        pmr::unordered_map<int, pmr::string> u(&up);
        u.emplace(1, "x");
        assert(u[1].get_allocator().resource() == &up);
        // (one that cannot be moved)
        pmr::map<int, std::atomic<int>> f(&up);
        ++f[3];
        assert(f[3] == 1);
        const pmr::string copy = u[1];
        assert(copy.get_allocator().resource() == pmr::get_default_resource());
    }
    assert(up.bytes == 0);
    assert(pmr::set_default_resource(&up) == pmr::new_delete_resource());
    assert(pmr::get_default_resource() == &up);
    pmr::set_default_resource(nullptr);
    assert(*pmr::get_default_resource() == *pmr::new_delete_resource());
    try {
        static_cast<void>(pmr::null_memory_resource()->allocate(1));
        assert(false);
    } catch (const std::bad_alloc &) {
    }

    using A = pmr::polymorphic_allocator<char>;
    const A a(&up);
    const std::tuple<int, pmr::string, pmr::vector<int>> t(std::allocator_arg,
                                                           a, 1, "x", 2);
    assert(std::get<1>(t).get_allocator() == a && std::get<2>(t).size() == 2);
    const std::tuple<int, pmr::string, pmr::vector<int>> n(std::allocator_arg,
                                                           a),
        c(std::allocator_arg, a, t);
    assert(std::get<2>(n).get_allocator() == a && c == t &&
           std::get<1>(c).get_allocator() == a);
    static_assert(std::uses_allocator_v<pmr::string, A> &&
                  !std::uses_allocator_v<std::string, A>);

    const long before = up.bytes;
    {
        using Inner = std::vector<int, pmr::polymorphic_allocator<int>>;
        using Scoped =
            std::scoped_allocator_adaptor<pmr::polymorphic_allocator<Inner>>;
        std::vector<Inner, Scoped> v((Scoped(&up)));
        v.emplace_back(5);
        v.push_back({1, 2});
        v.resize(4);
        assert(v[0].size() == 5 && v[1].size() == 2 &&
               v[0].get_allocator().resource() == &up &&
               v[3].get_allocator().resource() == &up);
        assert(v.get_allocator() == Scoped(&up) &&
               v.get_allocator() != Scoped(pmr::new_delete_resource()));
    }
    {
        using One = std::allocator<std::pair<const int, pmr::string>>;
        Counting inner;
        using Scoped = std::scoped_allocator_adaptor<
            One, pmr::polymorphic_allocator<char>>;
        std::map<int, pmr::string, std::less<int>, Scoped> m(
            Scoped{One(), pmr::polymorphic_allocator<char>(&inner)});
        m[3] = "a text that is longer than the object";
        m.emplace(4, "y");
        assert(inner.bytes > 0 && m[4].get_allocator().resource() == &inner);
    }
    assert(up.bytes == before);
}
