struct A { int v; constexpr int *operator->() [[clang::lifetimebound]] { return &v; } };
