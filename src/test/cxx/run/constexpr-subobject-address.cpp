// A reference bound through a cast to a base class reference, *(T *)&x,
// designates the base subobject of a static object; two subobjects of one
// object compare equal where their offsets in it are the same.
#include <stdio.h>

struct Bottom {
    int tag = 1;
};
struct Left : Bottom {
    int l = 2;
};
struct Right : Bottom {
    int r = 3;
};
struct Both : Left, Right {
    int b = 4;
};

constexpr Both both;
constexpr const Bottom &left_bottom = (const Left &)both;
constexpr const Bottom &right_bottom = (const Right &)both;
static_assert(&left_bottom != &right_bottom, "two Bottom subobjects");
static_assert(&left_bottom == &(const Bottom &)(const Left &)both, "");
static_assert((const void *)&both == (const void *)&left_bottom, "");
static_assert((const void *)&both.b != (const void *)&right_bottom, "");
static_assert((const void *)&both == (const void *)(const Left *)&both,
              "a first base at the object's address");
static_assert((const void *)&both.b != (const void *)(const Right *)&both,
              "");

int main()
{
    printf("%d %d %d\n", left_bottom.tag, right_bottom.tag,
           static_cast<const Right &>(both).r);
    return (const void *)&left_bottom == (const void *)&right_bottom;
}
