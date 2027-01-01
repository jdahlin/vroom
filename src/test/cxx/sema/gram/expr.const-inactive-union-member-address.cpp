// [expr.const]/5.9: taking the address of an inactive union member is allowed
// in a constant expression, while reading through it is not.
union U {
  int a, b;
};

constexpr U u = U();
static_assert(u.a == 0, "");
constexpr const int *bp = &u.b;
constexpr int b = *bp; /*% error */
