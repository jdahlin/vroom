// [dcl.stc]/1: a function template declared with the extern storage-class
// specifier, declared and defined (as gtest-matchers.h's ResolveAsString).
template <class T> extern int size_class(const void *);
template <class T> extern T twice(T x) { return x + x; }
template <class T> extern int size_class(const void *) {
    return sizeof(T) == 4 ? 0 : 1;
}

int main() {
    if (size_class<int>(nullptr) != 0)
        return 1;
    if (size_class<char>(nullptr) != 1)
        return 2;
    if (twice(21) != 42)
        return 3;
    return 0;
}
