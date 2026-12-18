// Protobuf thread_safe_arena.h:261: alignas(...) followed by
// [[clang::require_constant_initialization]] (ABSL_CONST_INIT in C++17) on a
// static data member declaration inside a class.
// EXPECT: pass
struct ThreadSafeArena {
    alignas(64) [[clang::require_constant_initialization]] static int
        lifecycle_id_;
};

int main()
{
    (void)sizeof(ThreadSafeArena);
    return 0;
}
