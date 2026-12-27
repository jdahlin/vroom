/* cxx-run-flags: -std=c++20 -w */
/* [ext:clang_attributes]: cfi_unchecked_callee on a pointer to a function changes no call */
static int one() { return 1; }
struct Library {
    decltype(&::one) p __attribute__((cfi_unchecked_callee));
    int (*q)() __attribute__((cfi_unchecked_callee));
};
int main()
{
    Library l{one, one};
    return l.p() + l.q() != 2;
}
