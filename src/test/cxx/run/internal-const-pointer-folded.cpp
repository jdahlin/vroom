/* A read of an internal const pointer with a constant initializer is that
   value, and the variable is not emitted, as clang's. */
static int f() { return 3; }
static int (*const a)() = f;
static const int *const q = nullptr;
int main() { return !(a() == 3 && q == nullptr); }
