// Smart pointers to an abstract class, of which there is no array: the constructors of the array forms must not form one.
#include <memory>
#include <type_traits>

struct Shape {
    virtual ~Shape() = default;
    virtual int sides() const = 0;
};
struct Square : Shape {
    int sides() const override { return 4; }
};

int main()
{
    std::unique_ptr<Shape> one = std::make_unique<Square>();
    one = std::make_unique<Square>();
    std::shared_ptr<Shape> two = std::make_shared<Square>();
    std::shared_ptr<Shape> three(new Square);
    static_assert(std::is_convertible_v<std::unique_ptr<int *[]>, std::unique_ptr<const int *const[]>>);
    struct Base {};
    struct Derived : Base {};
    static_assert(!std::is_convertible_v<std::unique_ptr<Derived[]>, std::unique_ptr<const Base[]>>);
    static_assert(!std::is_constructible_v<std::shared_ptr<Base[]>, Derived *>);
    return one->sides() + two->sides() + three->sides() == 12 ? 0 : 1;
}
