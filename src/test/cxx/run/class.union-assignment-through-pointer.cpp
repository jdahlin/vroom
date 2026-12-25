/* cxx-run-flags: -std=c++20 */
// [class.union]/6: a constexpr function that assigns through a pointer to a member of a union it was given may be a constant
// expression: which member is active is the caller's to say ([dcl.constexpr]/6)
union U {
    int a;
    float b;
};
constexpr int assigned(U u) {
    *&u.b = 2;
    return static_cast<int>(u.b);
}
static_assert(assigned(U{.b = 1}) == 2);
int main() { return assigned(U{.b = 1}) - 2; }
