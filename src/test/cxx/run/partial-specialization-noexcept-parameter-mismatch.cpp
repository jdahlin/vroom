/* [temp.deduct.type]/8, [temp.class.spec.match]: partial specializations
   whose function types say noexcept(NE), NE a bool parameter (libstdc++'s
   _Weak_result_type_impl, C++17 and later): matching a function pointer
   against the member function pointer ones is a mismatch of the types, not
   of a noexcept-specifier, which the analysis could not tell and refused
   (std::bind in OpenTTD's gfxinit.cpp). */
template <class F> struct Result;
template <class Res, class... A, bool NE> struct Result<Res (*)(A...) noexcept(NE)> {
    static constexpr int kind = 1;
};
template <class Res, class C, class... A, bool NE>
struct Result<Res (C::*)(A...) noexcept(NE)> {
    static constexpr int kind = 2;
};
template <class Res, class... A, bool NE>
struct Result<Res (*)(A..., ...) noexcept(NE)> {
    static constexpr int kind = 3;
};
struct S {
    void member(int);
};
static void plain(int) {}
static void thrower(int) noexcept {}
int main()
{
    if (Result<void (*)(int)>::kind != 1)
        return 1;
    if (Result<void (S::*)(int)>::kind != 2)
        return 2;
    if (Result<void (*)(int) noexcept>::kind != 1)
        return 3;
    if (Result<void (*)(int, ...)>::kind != 3)
        return 4;
    plain(1);
    thrower(2);
    return 0;
}
