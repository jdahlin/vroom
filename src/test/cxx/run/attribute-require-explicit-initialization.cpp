// [dcl.attr.grammar]/6, [impl.clang]: clang::require_explicit_initialization
// after a member's name only asks for a diagnostic when an aggregate
// initializer leaves the member out (absl's ABSL_REQUIRE_EXPLICIT_INIT)
struct Amount {
    const unsigned long num [[clang::require_explicit_initialization]] = 1;
    const int unit [[clang::require_explicit_initialization]] = 2;
};

int main()
{
    Amount a = {5, 6};
    if (a.num != 5 || a.unit != 6)
        return 1;
    return 0;
}
