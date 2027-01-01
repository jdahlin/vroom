// whether a bind can be called is a question with an answer, which chooses between two overloads (spirv-tools)
#include <assert.h>
#include <functional>
#include <type_traits>

struct Counter {
    int n = 0;
    void add(int *by) { n += *by; }
};
static int chosen(const std::function<void(int *)> &f)
{
    int two = 2;
    f(&two);
    return 1;
}
static int chosen(const std::function<void(const int *)> &) { return 2; }

int main()
{
    Counter c;
    assert(chosen(std::bind(&Counter::add, &c, std::placeholders::_1)) == 1 && c.n == 2);
    auto b = std::bind(&Counter::add, &c, std::placeholders::_1);
    static_assert(std::is_invocable_v<decltype(b) &, int *>);
    static_assert(!std::is_invocable_v<decltype(b) &, const int *>);
    auto twice = std::bind<long>([](int x) { return x * 2; }, std::placeholders::_1);
    static_assert(std::is_same_v<decltype(twice(4)), long>);
    assert(twice(4) == 8);
    std::bind<void>([](int &x) { return ++x; }, std::ref(c.n))();
    assert(c.n == 3);
}
