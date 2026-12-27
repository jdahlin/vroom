/* diag-vxx-flags: -std=c++20  */
/* sema2: [ext:gnu_attributes] the visibility a class template's declaration
   after its definition asks for: ignored with a warning, or the
   definition's (Boost.Asio's experimental channels) */
template <class T> struct Plain {
};
template <class T> struct __attribute__((visibility("default"))) Plain;
template <class T> struct __attribute__((type_visibility("default"))) Plain;
template <class T> struct __attribute__((visibility("default"))) Same {
};
template <class T> struct __attribute__((visibility("default"))) Same;
template <class T> struct __attribute__((visibility("hidden"))) Same;
Plain<int> plain;
Same<int> same;
