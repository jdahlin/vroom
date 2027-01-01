// What unique_ptr and vector do themselves instead of asking default_delete and allocator, and where they must ask:
// a program's specialization ([namespace.std]/2), and a class that lets only its deleter delete it.
#include <cassert>
#include <deque>
#include <forward_list>
#include <functional>
#include <list>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <vector>

static int ended, own_deletes, asked, allocations;

class HiddenEnd
{
    ~HiddenEnd()
    {
        ++ended;
    }
    friend struct std::default_delete<HiddenEnd>;
};
class HiddenDelete
{
    void operator delete(void *p)
    {
        ++own_deletes;
        ::operator delete(p);
    }
    friend struct std::default_delete<HiddenDelete>;

  public:
    static HiddenDelete *make()
    {
        return new HiddenDelete;
    }
};
struct Special {
};
template <> struct std::default_delete<Special> {
    void operator()(Special *p) const
    {
        ++asked;
        delete p;
    }
};
struct Base {
    virtual ~Base()
    {
        ++ended;
    }
};
struct Derived : Base {
    ~Derived() override
    {
        ++ended;
    }
};
struct Later;
struct Holder {
    std::unique_ptr<Later> p;
    Holder();
    ~Holder();
};
struct Later {
    ~Later()
    {
        ++ended;
    }
};
Holder::Holder() : p(new Later)
{
}
Holder::~Holder() = default;

struct Mine {
    int v;
};
template <> class std::allocator<Mine>
{
  public:
    using value_type = Mine;
    Mine *allocate(std::size_t n)
    {
        ++allocations;
        return static_cast<Mine *>(::operator new(n * sizeof(Mine)));
    }
    void deallocate(Mine *p, std::size_t)
    {
        --allocations;
        ::operator delete(p);
    }
    bool operator==(const allocator &) const
    {
        return true;
    }
    bool operator!=(const allocator &) const
    {
        return false;
    }
};
struct alignas(64) Wide {
    char c[64];
};

// an allocator without a default constructor: a question about the container's is answered
template <class T> struct Given {
    using value_type = T;
    Given(const Given &);
    T *allocate(std::size_t);
    void deallocate(T *, std::size_t);
};
template <class C>
constexpr bool asks_no_default = !std::is_nothrow_default_constructible_v<C>;
static_assert(asks_no_default<std::vector<int, Given<int>>>);
static_assert(asks_no_default<std::vector<bool, Given<bool>>>);
static_assert(asks_no_default<std::deque<int, Given<int>>>);
static_assert(asks_no_default<std::list<int, Given<int>>>);
static_assert(asks_no_default<std::forward_list<int, Given<int>>>);
static_assert(asks_no_default<
              std::basic_string<char, std::char_traits<char>, Given<char>>>);
static_assert(std::is_nothrow_default_constructible_v<std::vector<int>>);

#if __cplusplus >= 202002L
constexpr int sum()
{
    std::vector<int> v{1, 2};
    v.push_back(3);
    int s = 0;
    for (int i : v)
        s += i;
    return s;
}
static_assert(sum() == 6);
#endif
#if __cplusplus > 202002L
constexpr int owned()
{
    std::unique_ptr<int> p(new int(4));
    return *p;
}
static_assert(owned() == 4);
#endif

int main()
{
    {
        std::unique_ptr<HiddenEnd> p(new HiddenEnd);
    }
    assert(ended == 1);
    {
        std::unique_ptr<HiddenDelete> p(HiddenDelete::make());
    }
    assert(own_deletes == 1);
    {
        std::unique_ptr<Special> p(new Special), none;
    }
    assert(asked == 1);
    {
        std::unique_ptr<Derived> d = std::make_unique<Derived>();
        std::unique_ptr<Base> b = std::move(d);
        assert(b && !d);
    }
    assert(ended == 3);
    {
        std::unique_ptr<const Base> b(new Derived);
    }
    assert(ended == 5);
    {
        Holder h;
    }
    assert(ended == 6);
    {
        std::vector<Mine> v;
        v.push_back({1});
        v.push_back({2});
        assert(allocations == 1);
    }
    assert(allocations == 0);
    {
        std::vector<Wide> v(3);
        assert(reinterpret_cast<std::size_t>(v.data()) % alignof(Wide) == 0);
    }
    bool threw = false;
    try {
        std::vector<int> v(static_cast<std::size_t>(-1) / 2);
    } catch (const std::length_error &) {
        threw = true;
    }
    assert(threw);

    auto three = [] { return 3; };
    std::function<int()> f = three, none;
    assert(f.target_type() == typeid(three) && f.target<decltype(three)>());
    assert(none.target_type() == typeid(void));
}
