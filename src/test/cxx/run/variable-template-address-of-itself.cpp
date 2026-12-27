// [basic.scope.pdecl]/1: a variable template specialization's initializer
// names the specialization itself (fuzztest's RTTI-free type_id).
using TypeId = const void *;
template <class T> inline constexpr TypeId type_id = &type_id<T>;

int main()
{
    if (type_id<int> != &type_id<int>)
        return 1;
    return type_id<int> == type_id<char> ? 2 : 0;
}
