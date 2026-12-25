/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: a nested class's default member initializers name members
   declared later in an enclosing class: twice nested, in an anonymous union,
   and of a constexpr defaulted constructor, which is constant only with the
   initializer known */
struct outer {
    struct middle {
        struct deep {
            union {
                unsigned value = invalid;
                char bytes[4];
            };
            constexpr deep() = default;
        };
        const unsigned id = invalid + 1;
    };
    middle::deep third;
    middle fourth;
    static const unsigned invalid = 41;
};
static_assert(outer::middle::deep{}.value == 41);
static_assert(sizeof(outer::middle::deep) == 4);
static_assert(!__is_trivially_constructible(outer::middle::deep));

int main()
{
    outer o;
    return o.third.value == 41 && o.fourth.id == 42 ? 0 : 1;
}
