/* cxx-run-flags: -std=c++20 */
// [temp.over.link]/5: parameters are equivalent by position, not by name, so
// two partial specializations whose requires-clauses name parameters of
// different positions are distinct (libc++'s basic_common_reference for
// reference_wrapper), and a later one of the same template is still declared.
namespace lib {
template <class, class>
struct common { static constexpr int value = 0; };
template <class R, class T>
    requires(sizeof(R) == 1)
struct common<R, T> { static constexpr int value = 1; };
template <class T, class R>
    requires(sizeof(R) == 1)
struct common<T, R> { static constexpr int value = 2; };
}

template <class T> struct Member {};
template <class T>
struct lib::common<Member<T>, T *> { static constexpr int value = 3; };

int main()
{
    if (lib::common<char, int>::value != 1)
        return 1;
    if (lib::common<int, char>::value != 2)
        return 2;
    if (lib::common<Member<int>, int *>::value != 3)
        return 3;
    if (lib::common<int, int>::value != 0)
        return 4;
    return 0;
}
