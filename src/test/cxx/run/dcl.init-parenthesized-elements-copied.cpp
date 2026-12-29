//% flags -std=c++20
/* [dcl.init]/17.6.2.2: the elements of an aggregate made from a parenthesized
   list are copy-initialized, so no explicit constructor or conversion
   function makes one, also where the aggregate is directly initialized */
extern "C" int printf(const char *, ...);

struct View {
};
struct Text {
    int from = 0;
    Text() = default;
    Text(const char *) : from(1)
    {
    }
    explicit Text(View) : from(2)
    {
    }
};
struct Explicit {
    explicit operator int() const
    {
        return 3;
    }
};
struct Car {
    Text make, model;
    int year;
};
struct Number {
    int value;
};
union Either {
    Text text;
};
using Two = Text[2];

template <class T, class From>
concept cast_from = requires(From from) { static_cast<T>(from); };

static_assert(!__is_constructible(Car, View));
static_assert(__is_constructible(Car, const char *));
static_assert(!__is_constructible(Number, Explicit));
static_assert(!__is_constructible(Two, View));
static_assert(__is_constructible(Two, const char *));
static_assert(!__is_constructible(Either, View));
static_assert(!cast_from<Car, View>);
static_assert(cast_from<Car, const char *>);
static_assert(__is_constructible(Text, View));

int main()
{
    Car car("make");
    printf("%d %d %d\n", car.make.from, car.model.from, car.year);
}
