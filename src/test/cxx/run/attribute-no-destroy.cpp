// [impl.clang]: clang::no_destroy on a variable of static storage duration
// leaves its destructor out of the registrations at exit (protobuf's
// PROTOBUF_ATTRIBUTE_NO_DESTROY); without it the destructor runs and traps
struct Trap {
    int v = 3;
    constexpr ~Trap()
    {
        if (!__builtin_is_constant_evaluated())
            __builtin_trap();
    }
};

[[clang::no_destroy]] Trap global_trap;
[[clang::no_destroy]] static Trap file_static_trap;

int local()
{
    [[clang::no_destroy]] static Trap local_trap;
    return local_trap.v;
}

const Trap &instance()
{
    [[clang::no_destroy]] constinit static const Trap kept{};
    return kept;
}

int main()
{
    if (global_trap.v + file_static_trap.v + local() + instance().v != 12)
        return 1;
    return 0;
}
