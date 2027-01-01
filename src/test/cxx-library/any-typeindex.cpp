// <any> [any], <typeindex> [type.index]
#include <any>
#include <assert.h>
#include <map>
#include <memory>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

static int alive = 0;
template <int n> struct Counted {
    char more[n] = {};
    int v;
    Counted(int x) : v(x)
    {
        ++alive;
    }
    Counted(const Counted &x) : v(x.v)
    {
        ++alive;
    }
    Counted(Counted &&x) noexcept : v(x.v)
    {
        x.v = -1;
        ++alive;
    }
    ~Counted()
    {
        --alive;
    }
};
template <int n> static void holds()
{
    using T = Counted<n>;
    {
        std::any a = T(3), b = a, c;
        assert(alive == 2 && std::any_cast<T &>(b).v == 3);
        c = std::move(a);
        assert(!a.has_value() && std::any_cast<T>(&c)->v == 3);
        swap(b, a);
        assert(a.has_value() && !b.has_value() && alive == 2);
        a.emplace<T>(5);
        a.swap(c);
        assert(std::any_cast<const T &>(a).v == 3 &&
               std::any_cast<const T &>(c).v == 5);
        c = c;
        a = 1;
        assert(alive == 1 && std::any_cast<int>(a) == 1);
        const T moved = std::any_cast<T>(std::move(c));
        assert(moved.v == 5 && std::any_cast<T &>(c).v == -1);
    }
    assert(alive == 0);
}

int main()
{
    holds<1>();
    holds<100>();
    std::any a;
    assert(!a.has_value() && a.type() == typeid(void));
    a = std::string("text");
    assert(a.type() == typeid(std::string) &&
           std::any_cast<std::string>(a) == "text");
    assert(!std::any_cast<int>(&a) && !std::any_cast<int>(
                                          static_cast<std::any *>(nullptr)));
    try {
        std::any_cast<int>(a);
        assert(false);
    } catch (const std::bad_cast &e) {
        assert(e.what());
    }
    a = "literal";
    assert(std::any_cast<const char *>(a)[0] == 'l');
    auto v = std::make_any<std::vector<int>>({1, 2, 3});
    assert(std::any_cast<std::vector<int> &>(v).size() == 3);
    const std::any in(std::in_place_type<std::string>, 3, 'x');
    assert(std::any_cast<const std::string &>(in) == "xxx");
    static_assert(!std::is_constructible_v<std::any, std::unique_ptr<int>>);
    a.reset();
    assert(!a.has_value());

    const std::type_index i = typeid(int), j = typeid(double);
    assert(i == typeid(int) && i != j && (i < j) != (j < i) && i <= i &&
           i.hash_code() == typeid(int).hash_code() && *i.name() == 'i');
    std::map<std::type_index, int> m = {{i, 1}, {j, 2}};
    std::unordered_map<std::type_index, int> u(m.begin(), m.end());
    assert(m[typeid(double)] == 2 && u[typeid(int)] == 1);
}
