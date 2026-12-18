// Abseil absl/strings/numbers.cc: [[clang::require_constant_initialization]]
// on an explicit specialization of a static data member and on an out-of-class
// static data member definition of a class template.
// EXPECT: pass
template <typename T>
struct LookupTables {
    static const T kValues[];
    static const T kMore[];
};

template <typename T>
[[clang::require_constant_initialization]] const T LookupTables<T>::kMore[] = {
    1, 2};

template <>
[[clang::require_constant_initialization]] const int
    LookupTables<int>::kValues[] = {3, 4};

int main()
{
    return LookupTables<int>::kValues[0] + LookupTables<int>::kMore[0] - 4;
}
