enum class A : short {}; enum B : short {};
static_assert(__is_layout_compatible(A, B));
