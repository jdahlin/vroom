/* cxx-run-flags: -std=c++20 */
/* [namespace.def]/7: a namespace found in the inline namespace set is extended from the
   enclosing one, and what follows its '}' is in that one again (libc++'s std::ranges) */
namespace lib {
inline namespace v1 {
namespace ranges {}
template <class T> struct width { static constexpr int value = sizeof(T); };
} // namespace v1
} // namespace lib
namespace lib {
namespace ranges { int one() { return 1; } }
int after() { return 2; }
} // namespace lib
namespace lib::ranges { int two() { return 3; } }
namespace lib {
inline namespace v1 {
template <class T> bool wide(int v) { return lib::width<T>::value > 4 && (v) && v; }
} // namespace v1
} // namespace lib
int main()
{
    bool ok = lib::ranges::one() + lib::ranges::two() + lib::after() == 6 &&
              lib::wide<long long>(1) && !lib::wide<char>(1);
    return !ok;
}
