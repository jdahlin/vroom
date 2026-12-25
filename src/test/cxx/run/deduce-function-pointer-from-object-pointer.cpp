/* cxx-run-flags: -std=c++17 */
/* [temp.deduct.call]/4: R (*)(A...) is not deduced from a pointer to void or to
   an object, so the template is no candidate (WebKit's TrustedImmPtr) */
struct Pointer {
    int which;
    explicit constexpr Pointer(const void *) : which(1) {}
    template <class R, class... A> explicit Pointer(R (*)(A...)) : which(2) {}
    explicit constexpr Pointer(decltype(nullptr)) : which(3) {}
    explicit constexpr Pointer(unsigned long) : which(4) {}
};
struct Address {
    const void *pointer;
    int *object;
};
int function(int, char) { return 0; }
int main()
{
    Address a{nullptr, nullptr};
    if (Pointer(a.pointer).which != 1 || Pointer(a.object).which != 1)
        return 1;
    if (Pointer(reinterpret_cast<void *>(&function)).which != 1 ||
        Pointer(function).which != 2 || Pointer(nullptr).which != 3 ||
        Pointer(8ul).which != 4)
        return 2;
    return 0;
}
