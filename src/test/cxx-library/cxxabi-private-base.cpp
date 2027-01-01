// <cxxabi.h>; and a unique_ptr takes a pointer that only its maker may convert
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <memory>

struct Shape {
    virtual ~Shape() = default;
    virtual int sides() const { return 0; }
    static std::unique_ptr<Shape> square()
    {
        class Square : Shape
        {
            int sides() const override { return 4; }
            friend struct Shape;
        };
        return std::unique_ptr<Shape>(new Square);
    }
};

namespace space { template <class T> struct Box {}; }

int main()
{
    assert(Shape::square()->sides() == 4);
    int status = -1;
    char *name = abi::__cxa_demangle(typeid(space::Box<int>).name(), nullptr, nullptr, &status);
    assert(status == 0 && !std::strcmp(name, "space::Box<int>"));
    std::free(name);
}
