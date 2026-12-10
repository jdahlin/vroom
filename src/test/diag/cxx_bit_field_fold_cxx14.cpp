// [ext:clang_later_edition_features]: a fold in a bit-field's width is
// diagnosed although the class's first reading of it is rolled back
/* diag-flags: --target=x86_64-linux-gnu -std=c++14 -pedantic-errors */
template <class... T> struct X {
    unsigned bits : (sizeof(T) + ... + 0);
};
