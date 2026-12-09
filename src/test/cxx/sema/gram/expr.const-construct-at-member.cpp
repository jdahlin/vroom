// [expr.const]/5: placement new (std::construct_at) through a void *
// pointing to a class or union member subobject.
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

constexpr bool change_union_member() {
    union U {
        int a;
        int b;
    };
    U u = {.a = 1};
    std::construct_at<int>(&u.b, 2);
    return u.b == 2;
}
static_assert(change_union_member());

constexpr bool wrong_member_type() {
    union U {
        int x;
        float y;
    };
    U u = {.x = 1};
    std::construct_at<float>(&u.x, 1.0f);
    return true;
}
static_assert(wrong_member_type()); // expected-error {{constant expression}}

constexpr bool reconstruct_active_member() {
    union U {
        int x;
        float y;
    };
    U u = {.x = 1};
    std::construct_at<int>(&u.x, 5);
    return u.x == 5;
}
static_assert(reconstruct_active_member());
