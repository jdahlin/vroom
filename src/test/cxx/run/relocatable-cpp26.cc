// __builtin_is_cpp_trivially_relocatable (P2786 / [ext.clang]) on classes with
// user-declared copy assignment or implicitly deleted copy operations.

struct UserCopyAssign {
    int x;
    UserCopyAssign &operator=(const UserCopyAssign &o)
    {
        x = o.x;
        return *this;
    }
};

struct MoveOnly {
    int x;
    MoveOnly(MoveOnly &&) = default;
    MoveOnly &operator=(MoveOnly &&) = default;
};

struct NonRelocatable {
    int x;
    NonRelocatable(NonRelocatable &&o) : x(o.x) {}
    NonRelocatable &operator=(NonRelocatable &&o)
    {
        x = o.x;
        return *this;
    }
};

struct HoldsNonRelocatable {
    NonRelocatable n;
};

struct HasConst {
    const int x;
};

static_assert(!__builtin_is_cpp_trivially_relocatable(UserCopyAssign));
static_assert(__builtin_is_cpp_trivially_relocatable(MoveOnly));
static_assert(!__builtin_is_cpp_trivially_relocatable(NonRelocatable));
static_assert(!__builtin_is_cpp_trivially_relocatable(HoldsNonRelocatable));
static_assert(!__builtin_is_cpp_trivially_relocatable(HasConst));

int main() { return 0; }
