// [class.union]/5, [expr.const]/5: std::construct_at through a void *
// pointing to an inactive direct union member activates that member.
namespace std {
using size_t = decltype(sizeof(0));
}
void *operator new(std::size_t, void *p) { return p; }
namespace std {
template <typename T, typename... Args>
constexpr void construct_at(void *p, Args &&...args) {
    new (p) T((Args &&)args...);
}
} // namespace std

constexpr bool activate_inactive_union_member() {
    union U {
        int a;
        double b;
    };
    U u = {.a = 1};
    std::construct_at<double>(&u.b, 2.5);
    return u.b == 2.5;
}
static_assert(activate_inactive_union_member());

// [basic.life]/8: a pointer to the member designates its replacement.
constexpr int pointer_to_replaced_member() {
    union U {
        int a;
        double b;
    };
    U u = {.a = 1};
    int *p = &u.a;
    std::construct_at<double>(&u.b, 2.5);
    std::construct_at<int>(&u.a, 3);
    return *p;
}
static_assert(pointer_to_replaced_member() == 3);
