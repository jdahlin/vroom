// Protobuf src/google/protobuf/implicit_weak_message.cc:90: a constinit
// variable whose constexpr constructor takes the address of a member of
// the variable itself (via a prior extern declaration).
// EXPECT: pass
struct S;
extern S s;

struct S {
    int x;
    const int *p;
    constexpr S() : x(1), p(&s.x) {}
};

[[clang::require_constant_initialization]] S s;

int main()
{
    return s.p == &s.x ? 0 : 1;
}
