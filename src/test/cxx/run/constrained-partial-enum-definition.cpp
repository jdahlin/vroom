/* cxx-run-flags: -std=c++20 */
/* [temp.spec.partial.member]: a member enumeration defined outside a partial
   specialization whose template-head has a type-constraint. */
template <class T>
concept Wide = sizeof(T) >= 8;

struct Big {
    char bytes[8];
};

template <class T, class U>
struct S {
    enum class E : int;
};
template <class T, class U>
enum class S<T, U>::E { Value = 0 };

template <Wide C, class U>
struct S<C, U> {
    enum class E : int;
};
template <Wide C, class U>
enum class S<C, U>::E { Value = 1 };

int main()
{
    return static_cast<int>(S<char, double>::E::Value) * 2 +
           (static_cast<int>(S<Big, double>::E::Value) == 1 ? 0 : 1);
}
