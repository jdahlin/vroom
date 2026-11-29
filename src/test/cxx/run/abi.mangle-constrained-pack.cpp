// [abi:mangle.template-arg], [impl.clang]: a type-constrained template
// parameter pack is "Tp" "Tk" and the concept before its arguments
// (partition_alloc's Free)
extern "C" int printf(const char *, ...);
enum E { zero };
template <class H> concept hint = sizeof(H) <= 4;
template <E F = zero, hint... H> int release(void *, H... h)
{
    return static_cast<int>(sizeof...(h));
}
int main()
{
    int a = release(nullptr), b = release(nullptr, 1, 'c');
    printf("%d %d\n", a, b);
    return a != 0 || b != 2;
}
