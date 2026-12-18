/* diag-flags: -x c++ -std=c++11 */
/* diag-differs: vcc's wording; clang names the type, reports once per use */
// A nullability specifier on a typedef of a non-pointer type is an error,
// also when a template substitutes the type; on a member pointer it is fine.
struct X {};
typedef int (X::*_Nonnull member_pointer)(int);
typedef _Nonnull int (X::*moved_to_member_pointer)(int);
typedef _Nonnull int *pointer;
typedef _Nonnull int number;
template <typename T> struct AddNonNull {
    typedef _Nonnull T type;
};
AddNonNull<int *>::type fine = 0;
AddNonNull<int>::type bad;
