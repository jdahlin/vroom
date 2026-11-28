/* [basic.fundamental]/15: a value of type std::nullptr_t is a null pointer
   constant, in a constant expression too: nullptr passed to a
   decltype(nullptr) parameter, and a member initialized from nullptr
   through such a constructor (vcc's own table_index in sema.h) */
struct Index {
    constexpr Index() = default;
    constexpr Index(decltype(nullptr))
    {
    }
    unsigned value = 7;
};
struct Details {
    Index owner = nullptr;
    unsigned count = 0;
};
inline constexpr Details no_details{};
constexpr Index none = nullptr;
constexpr int is_null(decltype(nullptr) p)
{
    return p == nullptr;
}
static_assert(is_null(nullptr) == 1, "");
static_assert(no_details.owner.value == 7, "");
constexpr const char *null_text(decltype(nullptr) p)
{
    return p;
}
static_assert(null_text(nullptr) == nullptr, "");

int main()
{
    /* (a return, not an if: clang -O0 folds an if's constant condition
       and emits neither variable, which vcc does not do yet) */
    return no_details.owner.value + none.value + no_details.count - 14 +
           is_null(nullptr) - 1;
}
