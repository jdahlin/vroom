// std: c++20
// [dcl.align]/1, [cpp.pragma], [ext:gnu_attributes]: the alignment of a
// partial or explicit specialization is its own definition's; a template
// declared with alignas has it in its definition too (/6)
template <class T> struct X {
    char c;
    int i;
};
template <class T> struct alignas(32) X<T *> {
    char c;
};
template <> struct alignas(64) X<int> {
    char c;
};
template <class T> struct __attribute__((packed)) X<T &> {
    char c;
    int i;
};
#pragma pack(push, 2)
template <class T> struct X<T[]> {
    char c;
    int i;
};
template <> struct X<char> {
    char c;
    int i;
};
#pragma pack(pop)

template <unsigned N> struct alignas(N * 2) Declared;
template <unsigned N> struct alignas(N * 2) Declared {
    char c;
};

static int size_and_alignment(unsigned size, unsigned alignment,
                              unsigned expected_size,
                              unsigned expected_alignment)
{
    return size != expected_size || alignment != expected_alignment;
}

#define CHECK(type, size, alignment)                                           \
    size_and_alignment(sizeof(type), alignof(type), size, alignment)

int main()
{
    if (CHECK(X<int *>, 32, 32) || CHECK(X<int>, 64, 64))
        return 1;
    if (CHECK(X<int &>, 5, 1))
        return 2;
    if (CHECK(X<int[]>, 6, 2) || CHECK(X<char>, 6, 2))
        return 3;
    if (CHECK(X<long>, 8, 4) || CHECK(Declared<8>, 16, 16))
        return 4;
    return 0;
}
