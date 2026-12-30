/* unit.cpp: compiled by the old driver and by the library: the same bytes. */
#include "part.h"
#ifdef EXTRA
int extra = EXTRA;
#endif

struct Shape {
    virtual int area() const = 0;
    virtual ~Shape();
};
Shape::~Shape() = default;

struct Square final : Shape {
    explicit Square(int given) : side(given)
    {
    }
    int area() const override
    {
        return side * side * SCALE;
    }
    int side;
};

template <class T> T largest(T a, T b)
{
    return a < b ? b : a;
}

inline int kept_once(int x)
{
    static int calls = 0;
    return TWICE(x) + ++calls;
}

long edition = __cplusplus;
#ifdef __cpp_exceptions
int has_exceptions = 1;
#endif

struct Guard {
    int *count;
    ~Guard()
    {
        ++*count;
    }
};

int measure(const Shape &shape, int *count, void (*callback)())
{
    Guard guard{count};
    callback();
    return largest(shape.area(), kept_once(*count));
}

int of_square(int side)
{
    Square square(side);
    return square.area();
}
