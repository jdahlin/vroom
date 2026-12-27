/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
/* [impl.msvc] [[msvc::constexpr]] is of a function that is not constexpr, and of a return statement */
[[msvc::constexpr]] int alone();
[[msvc::constexpr]] constexpr int both();
[[msvc::constexpr]] consteval int immediate()
{
    return 1;
}
struct Class {
    [[msvc::constexpr]] constexpr int member();
};
template <class T> [[msvc::constexpr]] constexpr int of_template();
constexpr int returns()
{
    [[msvc::constexpr]] return 1;
}
