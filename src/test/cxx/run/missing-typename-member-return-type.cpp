/* cxx-run-flags: -std=c++98 -Wno-c++20-extensions */
// [temp.res]/5 (C++20, CWG560): Outer<T>::Inner* as an out-of-class
// member definition's return type without typename, compiled before
// C++20 as clang's extension.
template <class T> struct Outer {
    struct Inner {
        T value;
        Inner *self();
    };
};
template <class T>
Outer<T>::Inner *Outer<T>::Inner::self()
{
    value = 7;
    return this;
}

int main()
{
    Outer<int>::Inner i;
    if (i.self() != &i)
        return 1;
    return i.value != 7;
}
